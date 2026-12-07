#include "SessionUi.hpp"

#include <Geode/ui/BasedButtonSprite.hpp>
#include <Geode/ui/Button.hpp>
#include <Geode/ui/Notification.hpp>
#include <Geode/ui/Popup.hpp>
#include <Geode/ui/TextInput.hpp>
#include <Geode/utils/general.hpp>

#include "../core/Net.hpp"
#include "../core/UiLayout.hpp"

#include "Updater.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <initializer_list>
#include <memory>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <utility>
#include <vector>

using namespace geode::prelude;

namespace liveedit::ui {

namespace {

constexpr char const* kCodeFilter = "ABCDEFGHJKLMNPQRSTUVWXYZ23456789";
constexpr char const* kOverlayID = "live-editor-overlay";
constexpr char const* kWindowID = "live-editor-window";
constexpr char const* kSetupID = "live-editor-setup";
constexpr char const* kRoomsID = "live-editor-rooms";
constexpr char const* kHostID = "live-editor-host";
constexpr char const* kPasswordID = "live-editor-password";
constexpr float kRefreshInterval = 0.2f;
// How often the editor retries an update check on its own while it stays open.
constexpr float kAutoCheckInterval = 900.f;

cocos2d::ccColor3B const kInk{234, 240, 248};
cocos2d::ccColor3B const kMuted{150, 162, 178};
cocos2d::ccColor3B const kGold{255, 214, 96};
cocos2d::ccColor3B const kGreen{118, 232, 140};
cocos2d::ccColor3B const kRed{255, 124, 112};

// One visual system for every panel, so the windows read as one set: one
// window width, one type scale, one spacing rhythm and three button sizes.
// Pages lay themselves out from measured sizes, so this is the only place
// these numbers are chosen.
namespace style {

constexpr float kWindowWidth = 440.f;

// Text: the one sentence a page leads with, its instructions, fine print,
// and the session code.
constexpr float kHeadline = 0.5f;
constexpr float kBody = 0.4f;
constexpr float kCaption = 0.32f;
constexpr float kCode = 1.0f;

// Text fields share one size, so every panel's inputs line up.
constexpr float kInput = 0.8f;

// Buttons: one prominent action per page, ordinary actions, utilities.
struct Tier {
    float label = 0.5f;
    float height = 32.f;
};

constexpr Tier kPrimary{0.66f, 40.f};
constexpr Tier kSecondary{0.5f, 32.f};
constexpr Tier kSmall{0.36f, 24.f};

// Spacing: inside a row, and between lines.
constexpr float kGap = 6.f;
constexpr float kLine = 9.f;

}  // namespace style

cocos2d::ccColor3B colourOf(std::uint32_t rgb) {
    return cocos2d::ccColor3B{
        static_cast<GLubyte>((rgb >> 16) & 0xFF),
        static_cast<GLubyte>((rgb >> 8) & 0xFF),
        static_cast<GLubyte>(rgb & 0xFF),
    };
}

std::string upper(std::string value) {
    for (auto& c : value) {
        c = static_cast<char>(std::toupper(static_cast<unsigned char>(c)));
    }
    return value;
}

std::string trim(std::string value) {
    auto notSpace = [](unsigned char c) { return !std::isspace(c); };
    value.erase(value.begin(), std::find_if(value.begin(), value.end(), notSpace));
    value.erase(std::find_if(value.rbegin(), value.rend(), notSpace).base(), value.end());
    return value;
}

// Keeps labels inside their row without cutting a UTF-8 sequence in half.
std::string clip(std::string text, size_t max) {
    if (text.size() <= max) return text;
    size_t cut = max > 2 ? max - 2 : 0;
    while (cut > 0 && (static_cast<unsigned char>(text[cut]) & 0xC0) == 0x80) --cut;
    text.resize(cut);
    text += "..";
    return text;
}

bool validCode(std::string const& code) {
    if (code.size() != 5) return false;
    std::string alphabet = kCodeFilter;
    return std::all_of(code.begin(), code.end(), [&alphabet](char c) {
        return alphabet.find(c) != std::string::npos;
    });
}

// "4K7QP" -> "4 K 7 Q P", easy to read out over voice chat
std::string spacedOut(std::string const& code) {
    std::string out;
    for (char c : code) {
        if (!out.empty()) out += ' ';
        out += c;
    }
    return out;
}

// "http://192.168.1.10:3004/" -> "192.168.1.10:3004"
std::string relayHost(std::string url) {
    auto scheme = url.find("://");
    if (scheme != std::string::npos) url = url.substr(scheme + 3);
    while (!url.empty() && url.back() == '/') url.pop_back();
    return url;
}

bool isLoopback(std::string const& host) {
    return host.rfind("127.", 0) == 0 || host.rfind("localhost", 0) == 0 || host.rfind("[::1]", 0) == 0;
}

std::string currentRelay() {
    auto* mod = Mod::get();
    return mod ? trim(mod->getSettingValue<std::string>("server-url")) : std::string();
}

cocos2d::CCLabelBMFont* makeLabel(char const* text, char const* font, float scale,
                                  cocos2d::ccColor3B colour = kInk) {
    auto* label = cocos2d::CCLabelBMFont::create(text, font);
    if (!label) return nullptr;
    label->setScale(scale);
    label->setColor(colour);
    return label;
}

std::string savedCode() {
    auto* mod = Mod::get();
    if (!mod) return {};
    auto code = upper(trim(mod->getSavedValue<std::string>("last-code", "")));
    return validCode(code) ? code : std::string();
}

float nodeHeight(cocos2d::CCNode* node) {
    if (!node) return 0.f;
    return node->getContentSize().height * node->getScaleY();
}

// Adds one node's box, and every box inside it, to `out` (in `space`'s
// coordinates).
//
// This walks children because CCSprite::boundingBox() is the node's own content
// size and says nothing about what it contains: Geometry Dash's editor bars are
// menus and containers whose own size is 0x0, so asking one where it is got
// "nowhere" and the chip was told the EDIT OBJ / COLOR column was empty space.
// That is precisely where it then parked itself, covering those buttons.
void unionBox(cocos2d::CCNode* node, cocos2d::CCNode* space, cocos2d::CCRect& out) {
    if (!node || !space || !node->isVisible()) return;

    auto box = node->boundingBox();
    auto* parent = node->getParent();
    if (parent && box.size.width > 0.f && box.size.height > 0.f) {
        auto bottomLeft = space->convertToNodeSpace(parent->convertToWorldSpace(box.origin));
        auto topRight = space->convertToNodeSpace(
            parent->convertToWorldSpace({box.origin.x + box.size.width, box.origin.y + box.size.height}));

        cocos2d::CCRect rect(std::min(bottomLeft.x, topRight.x), std::min(bottomLeft.y, topRight.y),
                             std::fabs(topRight.x - bottomLeft.x),
                             std::fabs(topRight.y - bottomLeft.y));

        if (out.size.width <= 0.f || out.size.height <= 0.f) {
            out = rect;
        } else {
            float left = std::min(out.origin.x, rect.origin.x);
            float bottom = std::min(out.origin.y, rect.origin.y);
            float right = std::max(out.origin.x + out.size.width, rect.origin.x + rect.size.width);
            float top = std::max(out.origin.y + out.size.height, rect.origin.y + rect.size.height);
            out = cocos2d::CCRect(left, bottom, right - left, top - bottom);
        }
    }

    auto* children = node->getChildren();
    if (!children) return;
    for (unsigned i = 0; i < children->count(); ++i) {
        unionBox(static_cast<cocos2d::CCNode*>(children->objectAtIndex(i)), space, out);
    }
}

// A node's box in `space`'s coordinates, including its children. Used to measure
// Geometry Dash's own editor controls, which live at different depths in the
// node tree.
cocos2d::CCRect overlayBox(cocos2d::CCNode* node, cocos2d::CCNode* space) {
    if (!node || !space) return {};

    cocos2d::CCRect box{};
    unionBox(node, space, box);
    if (box.size.width <= 0.f || box.size.height <= 0.f) return {};
    return box;
}

// Every editor control the chip has to stay away from, measured from the real
// nodes. Guessing screen corners breaks on other aspect ratios and when the
// editor switches between build, delete, edit and view mode; measuring the
// nodes GD actually laid out does not.
std::vector<ui::Rect> editorObstacles(EditorUI* editor, cocos2d::CCNode* space) {
    std::vector<ui::Rect> obstacles;
    if (!editor || !space) return obstacles;

    cocos2d::CCNode* controls[] = {
        editor->m_playtestBtn,     editor->m_playtestStopBtn, editor->m_playtestPauseBtn,
        editor->m_playbackBtn,     editor->m_undoBtn,         editor->m_redoBtn,
        editor->m_deleteButton,    editor->m_deleteAllButton, editor->m_hideUIBtn,
        editor->m_showUIMenu,      editor->m_tabsMenu,        editor->m_createButtonBar,
        editor->m_editButtonBar,   editor->m_positionSlider,  editor->m_layerNextBtn,
        editor->m_layerPrevBtn,    editor->m_layerPlusBtn,    editor->m_copyPasteBtn,
        editor->m_swipeBtn,        editor->m_freeMoveBtn,     editor->m_buildModeBtn,
        editor->m_editModeBtn,     editor->m_deleteModeBtn,   editor->m_viewModeBtn,
        editor->m_deselectBtn,     editor->m_snapBtn,         editor->m_rotateBtn,
    };

    for (auto* control : controls) {
        auto box = overlayBox(control, space);
        if (box.size.width > 0.f && box.size.height > 0.f) {
            obstacles.push_back({box.origin.x, box.origin.y, box.size.width, box.size.height});
        }
    }

    // The top bar and the bottom toolbar are assembled from several nodes that
    // are not all exposed by name, so reserve those bands outright. Nothing the
    // mod draws may enter them.
    auto size = cocos2d::CCDirector::get()->getWinSize();
    obstacles.push_back({0.f, size.height - 46.f, size.width, 46.f});
    float toolbar = std::clamp(editor->m_toolbarHeight, 46.f, 150.f);
    obstacles.push_back({0.f, 0.f, size.width, toolbar});

    return obstacles;
}

// GD normally sizes a ButtonSprite from its label, which makes hand-placed rows
// drift by a few units between fonts and platforms. An explicit height makes
// every page measurable, so a stack can be laid out from real sizes.
geode::Button* makeButton(char const* text, style::Tier tier, geode::Button::ButtonCallback callback) {
    auto* sprite = ButtonSprite::create(text, 0, false, "bigFont.fnt", "GJ_button_01.png", tier.height, tier.label);
    if (!sprite) return nullptr;

    auto* button = Button::createWithNode(sprite, std::move(callback));
    if (button) button->setTouchMultiplier(1.15f);
    return button;
}

bool onScene(char const* id) {
    auto* scene = cocos2d::CCDirector::get()->getRunningScene();
    return scene && scene->getChildByID(id) != nullptr;
}

/* ------------------------------------------------------------------------- */
/* Editor chip                                                               */
/* ------------------------------------------------------------------------- */

class LiveOverlay : public cocos2d::CCNode {
public:
    static LiveOverlay* create(std::shared_ptr<Session> session, EditorUI* editor, LevelEditorLayer* level) {
        auto* node = new LiveOverlay();
        if (node && node->setup(std::move(session), editor, level)) {
            node->autorelease();
            return node;
        }
        CC_SAFE_DELETE(node);
        return nullptr;
    }

    bool setup(std::shared_ptr<Session> session, EditorUI* editor, LevelEditorLayer* level) {
        if (!CCNode::init()) return false;

        m_session = std::move(session);
        m_editor = editor;
        m_level = level;
        this->setID(kOverlayID);

        auto menu = cocos2d::CCMenu::create();
        menu->setPosition({0.f, 0.f});
        this->addChild(menu, 1);

        // Small enough to stay out of the way, still a comfortable tap target.
        m_chipSprite = ButtonSprite::create("LIVE", "bigFont.fnt", "GJ_button_01.png", 0.5f);
        m_chip = CCMenuItemSpriteExtra::create(m_chipSprite, this, menu_selector(LiveOverlay::onOpen));
        menu->addChild(m_chip);

        // The sizes the chip is drawn at before any adapting, so the layout can
        // scale it without the scale feeding back into its own measurement.
        m_chipBaseWidth = m_chipSprite ? m_chipSprite->getContentSize().width * m_chipSprite->getScaleX() : 74.f;
        m_chipBaseHeight = m_chipSprite ? m_chipSprite->getContentSize().height * m_chipSprite->getScaleY() : 38.f;

        m_hint = makeLabel("play together", "chatFont.fnt", style::kBody, kGold);
        if (m_hint) {
            // Centred on the chip and placed by the layout code, never behind it.
            m_hint->setAnchorPoint({0.5f, 0.5f});
            this->addChild(m_hint, 2);
        }

        // A round button in the editor's own style that checks for updates, so
        // the check is visible and can be run by hand. The badge lights up when
        // a newer build is waiting.
        if (auto* arrow = cocos2d::CCDrawNode::create()) {
            cocos2d::ccColor4F gold{1.f, 0.84f, 0.376f, 1.f};
            arrow->drawSegment({0.f, -8.f}, {0.f, 2.f}, 3.f, gold);
            cocos2d::CCPoint head[] = {{-7.f, 1.f}, {7.f, 1.f}, {0.f, 10.f}};
            arrow->drawPolygon(head, 3, gold, 0.f, gold);
            // A draw node has no size of its own, and a round button sprite
            // fits its icon by dividing by that size: zero made the scale 999,
            // so this little gold arrow was drawn thirteen thousand pixels
            // wide and its fill covered the whole editor in yellow. Give it
            // the box it is drawn in and it is fitted like any other icon.
            arrow->setContentSize({20.f, 20.f});

            auto* circle = geode::CircleButtonSprite::create(
                arrow, geode::CircleBaseColor::Green, geode::CircleBaseSize::Small);
            if (circle) {
                m_update = CCMenuItemSpriteExtra::create(circle, this, menu_selector(LiveOverlay::onUpdate));
                menu->addChild(m_update);
                m_updateBase = m_update->getContentSize().width * m_update->getScaleX();
            }

            m_updateBadge = cocos2d::CCDrawNode::create();
            if (m_updateBadge) {
                cocos2d::ccColor4F dot{1.f, 0.55f, 0.2f, 1.f};
                m_updateBadge->drawDot({0.f, 0.f}, 4.5f, dot);
                m_updateBadge->setVisible(false);
                this->addChild(m_updateBadge, 3);
            }
        }

        layout();
        refreshChip();
        return true;
    }

    void onEnter() override {
        CCNode::onEnter();
        layout();
        this->scheduleUpdate();
    }

    // Playtesting pushes a scene, which calls onExit/onEnter on the editor
    // without destroying it, so the session must survive that. Only the node
    // actually going away ends the session.
    ~LiveOverlay() override {
        if (m_session) m_session->detach();
    }

    void update(float dt) override {
        if (!m_session) return;

        // Geometry Dash's own "hide UI" hides every editor control; the chip is
        // part of that interface, so it goes with them. The setting is the way
        // out if a future layout mistake ever puts the chip somewhere it cannot
        // be moved from - a switch that costs one line beats a broken screen.
        if (m_editor) this->setVisible(!m_editor->m_uiHidden && overlayEnabled());

        m_session->tick(dt);

        // Automatic update checks: one when the editor opens (in install()), then
        // again while it stays open, so a check that failed on a bad moment is
        // retried without the player doing anything.
        m_autoCheckCooldown -= dt;
        if (m_autoCheckCooldown <= 0.f) {
            m_autoCheckCooldown = kAutoCheckInterval;
            auto* mod = Mod::get();
            if (mod && mod->getSettingValue<bool>("auto-update")) update::checkForUpdates(true);
        }
        refreshUpdateButton();

        // Toolbars move when the editor changes mode, so the chip looks for a
        // free spot a few times a second. It only moves when the spot changes.
        m_layoutCooldown -= dt;
        if (m_layoutCooldown <= 0.f) {
            m_layoutCooldown = 0.4f;
            placeChip();
        }

        m_refreshCooldown -= dt;
        if (m_refreshCooldown > 0.f) return;
        m_refreshCooldown = kRefreshInterval;

        refreshChip();
        refreshCursors();
        refreshMismatch();
        refreshUpdate();
    }

private:
    bool overlayEnabled() const {
        auto* mod = Mod::get();
        return !mod || mod->getSettingValue<bool>("overlay-buttons");
    }

    // Base size times the current adaptation, never the sprite's own scale:
    // the layout sets that scale, and reading it back would compound it.
    float chipWidth() const { return m_chipBaseWidth * m_scale; }

    float chipHeight() const { return m_chipBaseHeight * m_scale; }

    void layout() {
        placeChip();
    }

    // Moves the chip and its status line together to a spot that covers none of
    // the editor's controls, and never leaves the screen. They are placed as one
    // block, so the label cannot end up in a toolbar band on its own.
    void placeChip() {
        auto size = cocos2d::CCDirector::get()->getWinSize();
        if (size.width <= 0.f || size.height <= 0.f) return;

        float buttonSize = m_update ? m_updateBase : 0.f;
        float buttonGap = m_update ? 8.f : 0.f;
        float rowHeight = std::max(m_chipBaseHeight, buttonSize);
        float rowWidth = buttonSize + buttonGap + m_chipBaseWidth;

        float labelWidth = m_hint ? m_hint->getContentSize().width * m_hint->getScaleX() : 0.f;
        float labelHeight = m_hint ? nodeHeight(m_hint) : 0.f;

        // Adapt rather than just relocate: the block drops its status line
        // before it shrinks, and shrinks before it is allowed to sit on a
        // control. Two buttons in a column is a sixth of a phone screen, which
        // is why the full-size version kept landing on the editor's own panels.
        auto fit = ui::fitOverlay({size.width, size.height}, rowWidth, rowHeight,
                                  labelWidth, labelHeight, editorObstacles(m_editor, this), 10.f);
        m_scale = fit.scale;

        if (m_chip) m_chip->setScale(fit.scale);
        if (m_update) m_update->setScale(fit.scale);

        float width = m_chipBaseWidth * fit.scale;
        float height = m_chipBaseHeight * fit.scale;
        float scaledButton = buttonSize * fit.scale;
        float gap = m_update ? buttonGap : 0.f;
        float rowW = scaledButton + gap + width;
        float rowH = std::max(height, scaledButton);

        float shownLabelHeight = fit.showHint ? labelHeight : 0.f;
        float lineGap = fit.showHint ? 4.f : 0.f;
        float boxHeight = rowH + shownLabelHeight + lineGap;

        float rowLeft = fit.spot.x - rowW * 0.5f;
        float rowY = fit.spot.y + (boxHeight - rowH) * 0.5f;
        float chipX = rowLeft + scaledButton + gap + width * 0.5f;

        if (m_chip) m_chip->setPosition({chipX, rowY});
        if (m_update) {
            float buttonX = rowLeft + scaledButton * 0.5f;
            m_update->setPosition({buttonX, rowY});
            if (m_updateBadge) {
                m_updateBadge->setPosition({buttonX + scaledButton * 0.3f, rowY + scaledButton * 0.3f});
            }
        }

        if (m_hint) {
            m_hint->setVisible(fit.showHint);
            if (fit.showHint) {
                float half = labelWidth * 0.5f;
                float low = half + 4.f;
                float x = std::clamp(chipX, low, std::max(low, size.width - half - 4.f));
                m_hint->setPosition({x, fit.spot.y - (boxHeight - shownLabelHeight) * 0.5f});
            }
        }
    }

    void refreshUpdateButton() {
        if (!m_updateBadge) return;
        m_updateBadge->setVisible(!update::availableVersion().empty());
    }

    // Round button: when a build is waiting it offers the install, otherwise it
    // shows the version and runs a check by hand.
    void onUpdate(CCObject*) {
        std::string current;
        if (auto* mod = Mod::get()) current = mod->getVersion().toNonVString(false);

        auto available = update::availableVersion();
        if (!available.empty()) {
            createQuickPopup(
                "Update Live Editor?",
                fmt::format("v{} is available - you have v{}. Download and install it now? "
                            "The new build is used the next time Geometry Dash starts.",
                            available, current),
                "Later",
                "Update",
                [](FLAlertLayer*, bool update) {
                    if (update) update::installAvailable();
                },
                true,
                false
            );
            return;
        }

        createQuickPopup(
            "Live Editor updates",
            fmt::format("You have v{}.\n{}", current.empty() ? "?" : current,
                        clip(update::status(), 90)),
            "Close",
            "Check now",
            [](FLAlertLayer*, bool check) {
                if (check) update::checkForUpdatesNow();
            },
            true,
            false
        );
    }

    void onOpen(CCObject*) {
        openWindow(m_session);
    }

    void refreshChip() {
        if (!m_hint) return;

        std::string text;
        cocos2d::ccColor3B colour = kMuted;

        // A remote edit that had to be ignored gets one line here. Losing an
        // edit silently is what makes two players think the mod is broken.
        auto notice = m_session->notice();
        if (!notice.empty()) {
            text = notice;
            colour = kGold;
        } else {
            switch (m_session->state()) {
                case Session::State::Idle:
                    text = "play together";
                    colour = kGold;
                    break;
                case Session::State::Connecting:
                    text = "connecting...";
                    break;
                case Session::State::WaitingForHost:
                    text = m_session->hasPendingMismatch() ? "check your level" : "downloading level...";
                    break;
                case Session::State::Active: {
                    text = m_session->code();
                    auto count = static_cast<int>(m_session->members().size());
                    if (!text.empty()) text += "  ";
                    text += count > 1 ? fmt::format("{} here", count) : std::string("waiting for a friend");
                    colour = kGreen;
                    break;
                }
                case Session::State::Failed:
                    text = "tap to fix";
                    colour = kRed;
                    break;
            }
        }

        // Only new words change the label's width, so only new words need the
        // block placed again.
        text = clip(text, 34);
        if (text != m_hintText) {
            m_hintText = text;
            m_hint->setString(text.c_str());
            placeChip();
        }
        m_hint->setColor(colour);

        // The window may have closed itself, so announce the session here too.
        auto state = m_session->state();
        if (state != m_lastState) {
            if (state == Session::State::Active) {
                Notification::create("You're building together", NotificationIcon::Success)->show();
            } else if (state == Session::State::Failed && !m_session->error().empty()) {
                Notification::create(m_session->error(), NotificationIcon::Error)->show();
            }
            m_lastState = state;
        }
    }

    void refreshCursors() {
        std::unordered_set<int> alive;

        if (m_session->settings().showCursors && m_session->state() == Session::State::Active && m_level) {
            for (auto const& peer : m_session->cursors()) {
                alive.insert(peer.member.id);

                auto it = m_cursorNodes.find(peer.member.id);
                cocos2d::CCNode* node = nullptr;
                if (it == m_cursorNodes.end()) {
                    node = makeCursorNode(peer.member);
                    if (!node) continue;
                    this->addChild(node, 20);
                    m_cursorNodes[peer.member.id] = node;
                } else {
                    node = it->second;
                }

                auto world = m_level->convertToWorldSpace(peer.position);
                node->setPosition(this->convertToNodeSpace(world));
            }
        }

        for (auto it = m_cursorNodes.begin(); it != m_cursorNodes.end();) {
            if (alive.find(it->first) == alive.end()) {
                it->second->removeFromParent();
                it = m_cursorNodes.erase(it);
            } else {
                ++it;
            }
        }
    }

    cocos2d::CCNode* makeCursorNode(proto::Member const& member) {
        auto node = cocos2d::CCNode::create();

        auto colour = colourOf(member.color);
        cocos2d::ccColor4F fill{
            colour.r / 255.f,
            colour.g / 255.f,
            colour.b / 255.f,
            1.f,
        };

        auto dot = cocos2d::CCDrawNode::create();
        dot->drawDot({0.f, 0.f}, 4.f, fill);
        node->addChild(dot);

        auto label = cocos2d::CCLabelBMFont::create(member.name.c_str(), "chatFont.fnt");
        label->setAnchorPoint({0.f, 0.5f});
        label->setPosition({7.f, 0.f});
        label->setScale(0.5f);
        label->setColor(colour);
        node->addChild(label);

        return node;
    }

    // A newer GitHub release was found while this session was open. The
    // updater only reports it; the prompt is shown here, on the game's own
    // main loop, so the popup is never created from a network callback.
    void refreshUpdate() {
        auto available = update::takeUpdatePrompt();
        if (available.empty()) return;

        std::string current;
        if (auto* mod = Mod::get()) current = mod->getVersion().toNonVString(false);

        createQuickPopup(
            "Update Live Editor?",
            fmt::format("v{} is available - you have v{}. Download and install it now? "
                        "The new build is used the next time Geometry Dash starts.",
                        available, current),
            "Later",
            "Update",
            [](FLAlertLayer*, bool update) {
                if (update) update::installAvailable();
            },
            true,
            false
        );
    }

    void refreshMismatch() {
        bool pending = m_session->hasPendingMismatch();
        if (pending && !m_mismatchShown) {
            m_mismatchShown = true;
            auto session = m_session;
            auto summary = m_session->mismatchSummary();
            createQuickPopup(
                "Different levels",
                summary + "\n\nJoin from any open level. Replace mine copies the host's objects "
                          "and level header (song, colours, background, start settings) into this "
                          "level, and erases your objects.",
                "Leave",
                "Replace mine",
                [session](FLAlertLayer*, bool replace) {
                    if (!session) return;
                    if (replace) {
                        session->acceptHostLevel();
                    } else {
                        session->rejectHostLevel();
                    }
                },
                true,
                false
            );
        } else if (!pending) {
            m_mismatchShown = false;
        }
    }

    std::shared_ptr<Session> m_session;
    EditorUI* m_editor = nullptr;
    LevelEditorLayer* m_level = nullptr;
    CCMenuItemSpriteExtra* m_chip = nullptr;
    cocos2d::CCNode* m_chipSprite = nullptr;
    float m_chipBaseWidth = 74.f;
    float m_chipBaseHeight = 38.f;
    float m_updateBase = 0.f;
    // The adaptation the layout chose this frame (1 = full size).
    float m_scale = 1.f;
    cocos2d::CCLabelBMFont* m_hint = nullptr;
    CCMenuItemSpriteExtra* m_update = nullptr;
    cocos2d::CCDrawNode* m_updateBadge = nullptr;
    std::string m_hintText;
    float m_layoutCooldown = 0.f;
    float m_refreshCooldown = 0.f;
    float m_autoCheckCooldown = kAutoCheckInterval;
    Session::State m_lastState = Session::State::Idle;
    bool m_mismatchShown = false;
    std::unordered_map<int, cocos2d::CCNode*> m_cursorNodes;
};

/* ------------------------------------------------------------------------- */
/* Panel base                                                                */
/* ------------------------------------------------------------------------- */

// Shared plumbing for the small panels: a content node centred like the main
// window, keyboard sliding for text fields, and the GD-styled button helper.
class Panel : public geode::Popup {
protected:
    cocos2d::CCNode* makeContent() {
        auto* node = cocos2d::CCNode::create();
        node->setPosition({m_size.width * 0.5f, m_size.height * 0.5f});
        m_mainLayer->addChild(node);
        return node;
    }

    // Every panel goes through here: it fits the panel to the screen it is on,
    // so nothing the mod draws can hang off the edge of a small display.
    bool initPanel(float width, float height) {
        if (!Popup::init(width, height)) return false;
        applyFit(0.f);
        return true;
    }

    // Centres the panel in the space that is left above the on-screen keyboard,
    // shrinking it when that space is too short. Sliding a tall panel upwards
    // instead (the obvious approach) pushes its title and close button off the
    // top of the screen, which is exactly what must not happen.
    void applyFit(float keyboard) {
        if (!m_mainLayer) return;
        auto screen = cocos2d::CCDirector::get()->getWinSize();
        auto fit = ui::fitPanel({screen.width, screen.height}, m_size.width, m_size.height,
                                keyboard, 10.f);
        m_mainLayer->setScale(fit.scale);
        m_mainLayer->setPosition({screen.width * 0.5f, fit.centerY});
    }

    void wireKeyboard(geode::TextInput* input) {
        if (!input) return;

        // Geode reports how far the field has to move up: its offset is
        // "keyboard top - field bottom". Adding the field's own screen position
        // back gives where the keyboard really starts, which is what the panel
        // has to fit above. Using the offset alone (a lift of ~20) would treat a
        // 150-unit keyboard as a 20-unit one and leave the field under it.
        input->setKeyboardOffsetCallback([this, input](float offset) {
            auto screen = cocos2d::CCDirector::get()->getWinSize();
            float fieldBottom = input->convertToWorldSpace({0.f, 0.f}).y;
            float covered = std::clamp(fieldBottom + std::max(0.f, offset), 0.f, screen.height);
            applyFit(covered);
        });
        input->setKeyboardHideCallback([this]() { applyFit(0.f); });
    }

    // Adds a button to a page; the stack or the row that owns it positions it.
    geode::Button* addButton(cocos2d::CCNode* parent, char const* text, style::Tier tier,
                             geode::Button::ButtonCallback callback) {
        auto* button = makeButton(text, tier, std::move(callback));
        if (button) parent->addChild(button);
        return button;
    }

    // A page is a column of lines: every line is placed under the previous one
    // using what it really measures. Longer names, extra members and a wider
    // text field push the rest down instead of being pushed off the panel.
    class Stack {
    public:
        explicit Stack(float top) : m_y(top) {}

        // One centred line, then move down past it.
        void line(cocos2d::CCNode* node, float gap = style::kLine) {
            if (!node || !node->isVisible()) return;
            float height = nodeHeight(node);
            node->setPosition({0.f, m_y - height * 0.5f});
            m_y -= height + gap;
        }

        // One row of items sharing a line, each at its own x.
        void row(std::initializer_list<std::pair<cocos2d::CCNode*, float>> items,
                 float gap = style::kLine) {
            float height = 0.f;
            for (auto const& item : items) {
                if (item.first && item.first->isVisible()) height = std::max(height, nodeHeight(item.first));
            }
            for (auto const& item : items) {
                if (item.first) item.first->setPosition({item.second, m_y - height * 0.5f});
            }
            m_y -= height + gap;
        }

    private:
        float m_y;
    };
};

/* ------------------------------------------------------------------------- */
/* Password prompt                                                           */
/* ------------------------------------------------------------------------- */

class PasswordPopup final : public Panel {
public:
    // Returns true only when the prompt is actually on screen. The caller keeps
    // the session's password request until then, so a popup that is still being
    // removed cannot swallow it.
    static bool open(std::shared_ptr<Session> session, std::string code) {
        if (!session || code.empty() || onScene(kPasswordID)) return false;
        auto* popup = create(std::move(session), std::move(code));
        if (!popup) return false;
        popup->show();
        return true;
    }

private:
    static PasswordPopup* create(std::shared_ptr<Session> session, std::string code) {
        auto* popup = new PasswordPopup();
        if (popup && popup->init(std::move(session), std::move(code))) {
            popup->autorelease();
            return popup;
        }
        CC_SAFE_DELETE(popup);
        return nullptr;
    }

    bool init(std::shared_ptr<Session> session, std::string code) {
        if (!initPanel(style::kWindowWidth, 240.f)) return false;

        m_session = std::move(session);
        m_code = std::move(code);
        if (!m_session) return false;

        this->setID(kPasswordID);
        this->setTitle("Password");

        auto* content = makeContent();

        auto* caption = makeLabel(fmt::format("Room {} is locked.", m_code).c_str(),
                                  "chatFont.fnt", style::kBody, kMuted);
        if (caption) content->addChild(caption);

        // If the relay already refused an attempt, say why under the caption.
        auto error = m_session->error();
        cocos2d::CCLabelBMFont* note = nullptr;
        if (!error.empty() && error.find("locked") == std::string::npos) {
            note = makeLabel(clip(error, 44).c_str(), "chatFont.fnt", style::kCaption, kRed);
            if (note) content->addChild(note);
        }

        m_input = TextInput::create(300.f, "Room password");
        if (m_input) {
            m_input->setMaxCharCount(64);
            m_input->setScale(style::kInput);
            m_input->setEnterCallback([this](std::string const&) { submit(); });
            content->addChild(m_input);
            wireKeyboard(m_input);
        }

        auto* join = addButton(content, "Join", style::kPrimary, [this](Button*) { submit(); });

        auto* hint = makeLabel("Ask the host for it - it is not saved.", "chatFont.fnt",
                               style::kCaption, kMuted);
        if (hint) content->addChild(hint);

        Stack stack(56.f);
        stack.line(caption);
        stack.line(note);
        stack.line(m_input);
        stack.line(join);
        stack.line(hint);

        return true;
    }

    void submit() {
        auto session = m_session;
        if (!session || !m_input) return;

        auto password = m_input->getString();
        auto code = m_code;
        this->onClose(nullptr);
        session->join(code, password);
    }

    std::shared_ptr<Session> m_session;
    std::string m_code;
    geode::TextInput* m_input = nullptr;
};

/* ------------------------------------------------------------------------- */
/* New session                                                               */
/* ------------------------------------------------------------------------- */

class HostPopup final : public Panel {
public:
    static void open(std::shared_ptr<Session> session) {
        if (!session || onScene(kHostID)) return;
        if (auto* popup = create(std::move(session))) popup->show();
    }

private:
    static HostPopup* create(std::shared_ptr<Session> session) {
        auto* popup = new HostPopup();
        if (popup && popup->init(std::move(session))) {
            popup->autorelease();
            return popup;
        }
        CC_SAFE_DELETE(popup);
        return nullptr;
    }

    bool init(std::shared_ptr<Session> session) {
        if (!initPanel(style::kWindowWidth, 280.f)) return false;

        m_session = std::move(session);
        if (!m_session) return false;

        this->setID(kHostID);
        this->setTitle("New session");

        auto* content = makeContent();

        auto* caption = makeLabel("Friends see it in the room list.\nYou'll get a code to send them.",
                                  "chatFont.fnt", style::kBody, kMuted);
        if (caption) content->addChild(caption);

        m_name = TextInput::create(300.f, "Room name (optional)");
        if (m_name) {
            m_name->setMaxCharCount(32);
            m_name->setScale(style::kInput);
            m_name->setEnterCallback([this](std::string const&) { submit(); });
            content->addChild(m_name);
            wireKeyboard(m_name);
        }

        m_password = TextInput::create(300.f, "Password (optional)");
        if (m_password) {
            m_password->setMaxCharCount(64);
            m_password->setScale(style::kInput);
            m_password->setEnterCallback([this](std::string const&) { submit(); });
            content->addChild(m_password);
            wireKeyboard(m_password);
        }

        auto* hint = makeLabel("A password keeps the room private.", "chatFont.fnt",
                               style::kCaption, kMuted);
        if (hint) content->addChild(hint);

        auto* createBtn = addButton(content, "Create session", style::kPrimary,
                                     [this](Button*) { submit(); });

        Stack stack(92.f);
        stack.line(caption);
        stack.line(m_name);
        stack.line(m_password);
        stack.line(hint);
        stack.line(createBtn);

        return true;
    }

    void submit() {
        auto session = m_session;
        if (!session) return;

        RoomOptions options;
        if (m_name) options.title = trim(m_name->getString());
        if (m_password) options.password = m_password->getString();

        this->onClose(nullptr);
        session->host(std::move(options));
    }

    std::shared_ptr<Session> m_session;
    geode::TextInput* m_name = nullptr;
    geode::TextInput* m_password = nullptr;
};

/* ------------------------------------------------------------------------- */
/* Room browser                                                              */
/* ------------------------------------------------------------------------- */

class RoomsPopup final : public Panel {
public:
    static void open(std::shared_ptr<Session> session) {
        if (!session || onScene(kRoomsID)) return;
        if (auto* popup = create(std::move(session))) popup->show();
    }

private:
    static RoomsPopup* create(std::shared_ptr<Session> session) {
        auto* popup = new RoomsPopup();
        if (popup && popup->init(std::move(session))) {
            popup->autorelease();
            return popup;
        }
        CC_SAFE_DELETE(popup);
        return nullptr;
    }

    bool init(std::shared_ptr<Session> session) {
        if (!initPanel(style::kWindowWidth, 290.f)) return false;

        m_session = std::move(session);
        if (!m_session) return false;

        this->setID(kRoomsID);
        this->setTitle("Rooms");
        this->scheduleUpdate();

        auto* content = makeContent();

        auto host = relayHost(currentRelay());
        auto* hostLabel = makeLabel(("on " + (host.empty() ? std::string("no relay set") : clip(host, 26))).c_str(),
                                    "chatFont.fnt", style::kCaption, kMuted);
        if (hostLabel) {
            hostLabel->setPosition({0.f, 96.f});
            content->addChild(hostLabel);
        }

        m_list = cocos2d::CCNode::create();
        m_list->setPosition({0.f, 0.f});
        content->addChild(m_list);

        auto* refresh = addButton(content, "Refresh", style::kSecondary, [this](Button*) {
            m_session->refreshRooms();
            m_signature = "\x01";
            rebuild();
        });
        auto* hostButton = addButton(content, "New session", style::kSecondary, [this](Button*) {
            auto session = m_session;
            this->onClose(nullptr);
            HostPopup::open(std::move(session));
        });

        if (refresh) refresh->setPosition({-96.f, -126.f});
        if (hostButton) hostButton->setPosition({92.f, -126.f});

        m_session->refreshRooms();
        rebuild();
        return true;
    }

    void update(float dt) override {
        if (!m_session) return;

        m_timer -= dt;
        if (m_timer <= 0.f && !m_session->roomsLoading()) {
            m_timer = 3.f;
            m_session->refreshRooms();
        }

        if (!m_session->roomsLoading()) {
            auto signature = signatureOf();
            if (signature != m_signature) {
                m_signature = std::move(signature);
                rebuild();
            }
        }
    }

    std::string signatureOf() const {
        std::string signature = m_session->roomsError();
        for (auto const& room : m_session->rooms().rooms) {
            signature += fmt::format("|{}:{}:{}", room.code, room.players, room.locked ? 1 : 0);
        }
        return signature;
    }

    void addNote(char const* text, cocos2d::ccColor3B colour) {
        auto* note = makeLabel(text, "chatFont.fnt", style::kBody, colour);
        if (note) {
            note->setPosition({0.f, 40.f});
            note->setAlignment(cocos2d::kCCTextAlignmentCenter);
            m_list->addChild(note);
        }
    }

    void rebuild() {
        if (!m_list) return;
        m_list->removeAllChildren();

        auto const& rooms = m_session->rooms().rooms;

        if (rooms.empty()) {
            if (m_session->roomsLoading()) {
                addNote("Looking for rooms...", kMuted);
            } else if (!m_session->roomsError().empty()) {
                addNote(m_session->roomsError().c_str(), kRed);
            } else {
                addNote("No rooms yet.\nPress New session, then send the code.", kMuted);
            }
            return;
        }

        // Rows are measured, so a longer room name or player count never
        // lands on the row below it.
        float top = 70.f;
        int index = 0;
        for (auto const& room : rooms) {
            if (index >= 5) break;
            float height = addRow(room, top);
            top -= height + style::kLine;
            ++index;
        }

        if (rooms.size() > 5) {
            auto* more = makeLabel(
                fmt::format("and {} more rooms", static_cast<int>(rooms.size()) - 5).c_str(),
                "chatFont.fnt", style::kCaption, kMuted);
            if (more) {
                more->setAnchorPoint({0.5f, 1.f});
                more->setPosition({0.f, top});
                m_list->addChild(more);
            }
        }
    }

    // One room as a measured block: its name on top, who is inside under it,
    // and Join level with both. Returns the block's height.
    float addRow(proto::RoomListing const& room, float top) {
        auto* row = cocos2d::CCNode::create();
        row->setPosition({0.f, top});
        m_list->addChild(row);

        auto* title = makeLabel(clip(room.title, 24).c_str(), "chatFont.fnt", style::kBody, kInk);
        float titleHeight = 0.f;
        if (title) {
            title->setAnchorPoint({0.f, 1.f});
            title->setPosition({-186.f, 0.f});
            row->addChild(title);
            titleHeight = nodeHeight(title);
        }

        int capacity = room.capacity > 0 ? room.capacity : 8;
        auto meta = fmt::format("{}/{}  {}", room.players, capacity, room.locked ? "private" : "open");
        auto* metaLabel = makeLabel(meta.c_str(), "chatFont.fnt", style::kCaption,
                                    room.locked ? kGold : kMuted);
        float metaHeight = 0.f;
        if (metaLabel) {
            metaLabel->setAnchorPoint({0.f, 1.f});
            metaLabel->setPosition({-186.f, -titleHeight - 2.f});
            row->addChild(metaLabel);
            metaHeight = nodeHeight(metaLabel);
        }

        float height = titleHeight + 2.f + metaHeight;
        auto* joinBtn = addButton(row, "Join", style::kSmall, [this, code = room.code](Button*) { join(code); });
        if (joinBtn) joinBtn->setPosition({186.f, -height * 0.5f});

        return height;
    }

    void join(std::string const& code) {
        auto session = m_session;
        if (!session) return;

        bool locked = false;
        for (auto const& room : session->rooms().rooms) {
            if (room.code == code) locked = room.locked;
        }

        this->onClose(nullptr);
        if (locked) {
            PasswordPopup::open(std::move(session), code);
        } else {
            session->join(code);
        }
    }

    std::shared_ptr<Session> m_session;
    cocos2d::CCNode* m_list = nullptr;
    std::string m_signature;
    float m_timer = 0.f;
};

/* ------------------------------------------------------------------------- */
/* Server setup                                                              */
/* ------------------------------------------------------------------------- */

class SetupPopup final : public Panel {
public:
    static void open(std::shared_ptr<Session> session) {
        if (!session || onScene(kSetupID)) return;
        if (auto* popup = create(std::move(session))) popup->show();
    }

private:
    static SetupPopup* create(std::shared_ptr<Session> session) {
        auto* popup = new SetupPopup();
        if (popup && popup->init(std::move(session))) {
            popup->autorelease();
            return popup;
        }
        CC_SAFE_DELETE(popup);
        return nullptr;
    }

    bool init(std::shared_ptr<Session> session) {
        if (!initPanel(style::kWindowWidth, 360.f)) return false;

        m_session = std::move(session);
        if (!m_session) return false;

        this->setID(kSetupID);
        this->setTitle("Server setup");
        this->scheduleUpdate();

        auto* content = makeContent();

        auto* caption = makeLabel("One PC hosts. Everyone else just pastes the address.",
                                  "chatFont.fnt", style::kBody, kMuted);
        if (caption) content->addChild(caption);

        // Three short lines. Measured like everything else, so the guide can
        // never run into the address field on a device with wider metrics.
        auto* steps = makeLabel(
            "1. Host: double-click \"Start Relay\" on one PC.\n"
            "2. Send the address it prints to friends; keep it open.\n"
            "3. Everyone: Paste below - it tests for you.",
            "chatFont.fnt", style::kBody, kInk);
        if (steps) content->addChild(steps);

        auto* note = makeLabel("Same Wi-Fi: the 192.168.x.x one. Online: the https one.",
                               "chatFont.fnt", style::kCaption, kMuted);
        if (note) content->addChild(note);

        m_input = TextInput::create(320.f, "192.168.1.20:3004");
        if (m_input) {
            m_input->setString(currentRelay());
            m_input->setScale(style::kInput);
            m_input->setEnterCallback([this](std::string const&) { save(); });
            content->addChild(m_input);
            wireKeyboard(m_input);
        }

        auto* pasteBtn = addButton(content, "Paste", style::kSmall, [this](Button*) { paste(); });
        auto* saveBtn = addButton(content, "Save", style::kSmall, [this](Button*) { save(); });
        auto* testBtn = addButton(content, "Test", style::kSecondary, [this](Button*) { test(); });
        auto* copyBtn = addButton(content, "Copy address for friends", style::kSecondary,
                                  [this](Button*) { copyShare(); });
        auto* checkBtn = addButton(content, "Check for updates", style::kSecondary,
                                   [this](Button*) { checkUpdates(); });
        // A bug report that carries the version, the relay, the counters and
        // the timings is worth a page of guessing. One press copies it.
        auto* reportBtn = addButton(content, "Copy session report", style::kSecondary,
                                    [this](Button*) { copyReport(); });

        m_status = makeLabel("", "chatFont.fnt", style::kBody, kMuted);
        if (m_status) {
            m_status->setAlignment(cocos2d::kCCTextAlignmentCenter);
            content->addChild(m_status);
        }

        // The footer belongs to the updater; the status above it answers
        // whatever the player just did, so the two never overwrite each other.
        m_version = makeLabel("", "chatFont.fnt", style::kCaption, kMuted);
        if (m_version) {
            m_version->setAlignment(cocos2d::kCCTextAlignmentCenter);
            content->addChild(m_version);
        }

        // Measured top-down stack, so the guide can never run into the field.
        Stack stack(104.f);
        stack.line(caption);
        stack.line(steps);
        stack.line(note);
        stack.line(m_input);
        stack.row({{pasteBtn, -126.f}, {saveBtn, 0.f}, {testBtn, 128.f}});
        stack.line(copyBtn);
        stack.line(checkBtn, style::kGap + 2.f);
        stack.line(reportBtn);
        stack.line(m_status);
        stack.line(m_version, 0.f);

        m_lastUpdate = update::status();
        if (m_version) m_version->setString(versionLine().c_str());
        return true;
    }

    void update(float dt) override {
        // A check started by Test or by Check for updates finishes while this
        // panel is open, so the footer follows the updater instead of freezing
        // at whatever it said.
        refreshVersion();
        refreshChecked();

        if (!m_testing || !m_session) return;
        if (m_session->roomsLoading()) return;

        m_testing = false;
        if (!m_session->roomsError().empty()) {
            setStatus(m_session->roomsError().c_str(), kRed);
        } else {
            auto count = static_cast<int>(m_session->rooms().rooms.size());
            setStatus(fmt::format("Relay reached - {} room(s). Next: Host or Browse.", count).c_str(), kGreen);
            // A relay that just proved it works is the right moment to ask it
            // for a newer build (unless the player turned that off).
            update::checkForUpdates(true);
        }
    }

    // The footer under the status line: the version in use, and what the
    // updater last found. The updater writes a short phrase for this line, so
    // nothing here has to read its messages back.
    std::string versionLine() const {
        std::string version;
        if (auto* mod = Mod::get()) version = mod->getVersion().toNonVString(false);

        auto& state = update::status();
        if (version.empty()) return "everyone uses the same address.";
        return fmt::format("v{} - {}", version, clip(state, 48));
    }

    void refreshVersion() {
        if (!m_version || update::status() == m_lastUpdate) return;
        m_lastUpdate = update::status();
        m_version->setString(versionLine().c_str());
    }

    // Check for updates asks GitHub even when automatic updates are off, then
    // reports the answer under the buttons - the same place Test reports to.
    void checkUpdates() {
        m_checkingUpdate = true;
        setStatus("Checking the GitHub releases...", kMuted);
        update::checkForUpdatesNow();
    }

    // The check runs on the network thread; once it is done its one-line result
    // is put under the buttons, coloured by what it says.
    void refreshChecked() {
        if (!m_checkingUpdate || update::busy()) return;
        m_checkingUpdate = false;

        auto& result = update::status();
        m_lastUpdate = result;
        if (m_version) m_version->setString(versionLine().c_str());

        if (result == "up to date" || result.rfind("downloaded", 0) == 0) {
            setStatus(result.c_str(), kGreen);
        } else if (result.find("available") != std::string::npos
                   || result.find("rate limiting") != std::string::npos
                   || result.find("checking") != std::string::npos) {
            setStatus(result.c_str(), kGold);
        } else {
            setStatus(result.c_str(), kRed);
        }
    }

    void setStatus(std::string const& text, cocos2d::ccColor3B colour) {
        if (!m_status) return;
        // Relay errors can be long sentences; keep them inside the panel.
        m_status->setString(clip(text, 60).c_str());
        m_status->setColor(colour);
    }

    // Every path writes the address through here, so a tidied URL is what ends
    // up in the setting whether it came from typing, pasting or the field's
    // Enter key.
    void store(std::string const& value) {
        if (auto* mod = Mod::get()) {
            mod->setSettingValue<std::string>("server-url", value);
        }
        if (m_input) m_input->setString(value);
    }

    bool save() {
        if (!m_input) return false;

        auto value = normaliseRelayUrl(m_input->getString());
        if (value.empty()) {
            setStatus("Enter the relay address first.", kRed);
            return false;
        }

        store(value);

        if (isLoopback(relayHost(value))) {
            setStatus("Saved. 127.0.0.1 only works on this PC.", kGold);
        } else {
            setStatus("Saved. Friends use this same address.", kGreen);
        }
        return true;
    }

    // One tap instead of typing a scheme, a port and a slash: take whatever the
    // relay printed, tidy it, save it and prove it works.
    void paste() {
        auto value = normaliseRelayUrl(clipboard::read());
        if (value.empty()) {
            setStatus("Clipboard is empty - copy the address the relay printed.", kRed);
            return;
        }

        store(value);
        test();
    }

    void copyShare() {
        auto value = normaliseRelayUrl(m_input ? m_input->getString() : std::string());
        if (value.empty()) value = normaliseRelayUrl(currentRelay());
        if (value.empty()) {
            setStatus("Set the address first.", kRed);
            return;
        }

        bool copied = clipboard::write(value);
        Notification::create(copied ? "Address copied - send it to your friends"
                                    : "Could not copy the address",
                            copied ? NotificationIcon::Success : NotificationIcon::Error)->show();
        setStatus(copied ? ("Copied: " + value) : std::string("Could not copy the address."),
                  copied ? kGreen : kRed);
    }

    // Everything a report needs, without a token, a password or any level
    // content: the same facts the panel already shows, plus the counters and
    // the scan timings nobody can see otherwise.
    void copyReport() {
        if (!m_session) return;

        auto text = m_session->diagnostics();
        if (clipboard::write(text)) {
            setStatus("Session report copied - paste it where you report the problem.", kGreen);
        } else {
            setStatus("Could not copy the session report.", kRed);
        }
    }

    void test() {
        if (!m_session) return;
        // Testing an address that was never stored would report on the old one.
        if (!save()) {
            m_testing = false;
            return;
        }
        m_testing = true;
        setStatus("Contacting the relay...", kMuted);
        m_session->refreshRooms();
    }

    std::shared_ptr<Session> m_session;
    geode::TextInput* m_input = nullptr;
    cocos2d::CCLabelBMFont* m_status = nullptr;
    cocos2d::CCLabelBMFont* m_version = nullptr;
    std::string m_lastUpdate;
    bool m_testing = false;
    bool m_checkingUpdate = false;
};

/* ------------------------------------------------------------------------- */
/* Build Together window                                                     */
/* ------------------------------------------------------------------------- */

class LivePopup : public Panel {
public:
    static LivePopup* create(std::shared_ptr<Session> session) {
        auto* popup = new LivePopup();
        if (popup && popup->init(std::move(session))) {
            popup->autorelease();
            return popup;
        }
        CC_SAFE_DELETE(popup);
        return nullptr;
    }

    bool init(std::shared_ptr<Session> session) {
        if (!initPanel(440.f, 290.f)) return false;

        m_session = std::move(session);
        if (!m_session) return false;

        this->setID(kWindowID);
        this->setTitle("Build Together");
        this->scheduleUpdate();

        buildIdlePage();
        buildSessionPage();
        refresh();

        auto state = m_session->state();
        m_lastState = state;
        // Opened mid-session (already Active)? Then stay open when it is already
        // running; otherwise the joiner's window closes itself once synced.
        m_closeWhenActive = state != Session::State::Active;
        return true;
    }

    void closeNow() {
        this->onClose(nullptr);
    }

    void update(float dt) override {
        if (!m_session) return;

        auto state = m_session->state();
        if (state == Session::State::Connecting || state == Session::State::WaitingForHost) {
            m_passwordPrompted = false;
            m_autoCopied = false;
        }
        if (state == Session::State::Idle || state == Session::State::Failed) {
            // Back on the start page: the next successful join should close the
            // window, whichever path started it (code, room list or password).
            m_closeWhenActive = true;
            m_passwordPrompted = false;
        }

        // A state change is more urgent than any notice still on screen.
        if (state != m_lastState) {
            m_lastState = state;
            m_noticeTimer = 0.f;
            refresh();
        }

        if (m_noticeTimer > 0.f) {
            m_noticeTimer -= dt;
            if (m_noticeTimer <= 0.f) {
                m_noticeTimer = 0.f;
                refresh();
            }
        }

        // A locked room refused the join: ask for the password once.
        if (m_session->wantsPassword() && !m_passwordPrompted) {
            auto code = m_session->passwordCode();
            if (code.empty()) {
                m_session->clearPasswordRequest();
                m_passwordPrompted = true;
            } else if (PasswordPopup::open(m_session, code)) {
                // Consume the request only once the prompt is really on screen.
                m_passwordPrompted = true;
                m_session->clearPasswordRequest();
            }
        }

        // Once the session is up, get out of the way and let them build. Done
        // with an action so the node is not freed inside the update loop.
        // The host keeps the window: their next step is sending the code.
        if (m_closeWhenActive && !m_closing && !m_session->isHost()
            && m_session->state() == Session::State::Active) {
            m_closing = true;
            this->runAction(cocos2d::CCSequence::create(
                cocos2d::CCDelayTime::create(0.8f),
                cocos2d::CCCallFunc::create(this, callfunc_selector(LivePopup::closeNow)),
                nullptr));
        }

        m_refreshCooldown -= dt;
        if (m_refreshCooldown > 0.f) return;
        m_refreshCooldown = kRefreshInterval;
        refresh();
    }

private:
    void buildIdlePage() {
        m_idle = cocos2d::CCNode::create();
        m_idle->setPosition({m_size.width * 0.5f, m_size.height * 0.5f});
        m_mainLayer->addChild(m_idle);

        auto* subtitle = makeLabel("Build the same level with a friend, live.", "chatFont.fnt",
                                   style::kHeadline, kMuted);
        if (subtitle) m_idle->addChild(subtitle);

        // The one-time setup belongs in the window, not only in the README.
        m_guide = makeLabel("First time? Press Server setup, then Paste.",
                            "chatFont.fnt", style::kCaption, kMuted);
        if (m_guide) m_idle->addChild(m_guide);

        auto* hostBtn = addButton(m_idle, "Host a session", style::kPrimary, [this](Button*) {
            HostPopup::open(m_session);
        });

        m_browseBtn = addButton(m_idle, "Browse rooms", style::kSecondary, [this](Button*) {
            RoomsPopup::open(m_session);
        });

        m_rejoinBtn = addButton(m_idle, "Rejoin", style::kSecondary, [this](Button*) { doRejoin(); });
        if (m_rejoinBtn) m_rejoinBtn->setVisible(false);

        m_codeInput = TextInput::create(240.f, "CODE FROM HOST");
        if (m_codeInput) {
            m_codeInput->setFilter(kCodeFilter);
            m_codeInput->setMaxCharCount(5);
            m_codeInput->setScale(style::kInput);
            m_codeInput->setEnterCallback([this](std::string const&) { doJoin(); });
            m_codeInput->setCallback([this](std::string const&) {
                if (m_pastedCode) {
                    m_pastedCode = false;
                    m_noticeTimer = 0.f;
                    setInfo("", kMuted);
                }
            });
            m_idle->addChild(m_codeInput);
            wireKeyboard(m_codeInput);
        }

        auto* joinBtn = addButton(m_idle, "Join", style::kSecondary, [this](Button*) { doJoin(); });

        m_info = makeLabel("", "chatFont.fnt", style::kCaption, kGold);
        if (m_info) {
            m_info->setAlignment(cocos2d::kCCTextAlignmentCenter);
            m_idle->addChild(m_info);
        }

        m_relay = makeLabel("", "chatFont.fnt", style::kCaption, kMuted);
        if (m_relay) {
            m_relay->setAnchorPoint({0.f, 0.5f});
            m_idle->addChild(m_relay);
        }

        auto* setupBtn = addButton(m_idle, "Server setup", style::kSmall, [this](Button*) {
            SetupPopup::open(m_session);
        });

        // One primary action, then the two ways in, then the code. Every line
        // is measured, so nothing here is a guessed Y coordinate.
        Stack stack(100.f);
        stack.line(subtitle);
        stack.line(m_guide);
        stack.line(hostBtn);
        stack.row({{m_browseBtn, -104.f}, {m_rejoinBtn, 104.f}});
        stack.row({{m_codeInput, -48.f}, {joinBtn, 100.f}});
        stack.line(m_info);
        stack.row({{m_relay, -200.f}, {setupBtn, 150.f}});

        // If the player just copied a code out of a chat, fill it in for them.
        auto clipCode = upper(trim(clipboard::read()));
        if (validCode(clipCode) && m_codeInput) {
            m_codeInput->setString(clipCode);
            m_pastedCode = true;
        }

        refreshRelayHint();
    }

    void buildSessionPage() {
        m_sessionPage = cocos2d::CCNode::create();
        m_sessionPage->setPosition({m_size.width * 0.5f, m_size.height * 0.5f});
        m_mainLayer->addChild(m_sessionPage);
        m_sessionPage->setVisible(false);

        m_codeLabel = makeLabel("", "bigFont.fnt", style::kCode, kGold);
        if (m_codeLabel) m_sessionPage->addChild(m_codeLabel);

        m_roomLabel = makeLabel("", "chatFont.fnt", style::kCaption, kGold);
        if (m_roomLabel) m_sessionPage->addChild(m_roomLabel);

        m_caption = makeLabel("", "chatFont.fnt", style::kHeadline, kInk);
        if (m_caption) m_sessionPage->addChild(m_caption);

        m_membersLabel = makeLabel("", "chatFont.fnt", style::kBody, kInk);
        if (m_membersLabel) {
            // The stack measures the whole list, so extra names push the status
            // line down instead of landing on top of it.
            m_membersLabel->setAlignment(cocos2d::kCCTextAlignmentCenter);
            m_sessionPage->addChild(m_membersLabel);
        }

        m_statusLabel = makeLabel("", "chatFont.fnt", style::kBody, kMuted);
        if (m_statusLabel) m_sessionPage->addChild(m_statusLabel);

        m_copyBtn = addButton(m_sessionPage, "Copy code", style::kSecondary, [this](Button*) {
            copyCode();
        });

        m_leaveBtn = addButton(m_sessionPage, "Leave", style::kSecondary, [this](Button*) { doLeave(); });

        layoutSessionPage();
    }

    void layoutSessionPage() {
        if (!m_sessionPage) return;

        // Measured top-down, so a long room name or extra members push the
        // lines below them down instead of landing on top of them.
        Stack stack(100.f);
        stack.line(m_codeLabel);
        stack.line(m_roomLabel);
        stack.line(m_caption);
        stack.line(m_membersLabel);
        stack.line(m_statusLabel);
        stack.row({{m_copyBtn, -80.f}, {m_leaveBtn, 92.f}});
    }

    void doJoin() {
        if (!m_session || !m_codeInput) return;

        auto code = upper(trim(m_codeInput->getString()));
        if (!validCode(code)) {
            showInfo("Codes are 5 letters or numbers, like 4K7QP.", kRed);
            return;
        }

        m_pastedCode = false;
        m_closeWhenActive = true;
        m_passwordPrompted = false;
        m_session->join(code);
        refresh();
    }

    void doRejoin() {
        auto code = savedCode();
        if (code.empty() || !m_session) return;

        if (m_codeInput) m_codeInput->setString(code);
        m_pastedCode = false;
        m_closeWhenActive = true;
        m_passwordPrompted = false;
        m_session->join(code);
        refresh();
    }

    void doLeave() {
        if (!m_session) return;
        m_closeWhenActive = true;
        m_session->leave();
        refresh();
    }

    void copyCode() {
        if (!m_session) return;

        auto code = m_session->code();
        if (code.empty()) return;

        bool copied = clipboard::write(code);
        Notification::create(copied ? "Session code copied" : "Could not copy the code",
                            copied ? NotificationIcon::Success : NotificationIcon::Error)->show();
    }

    void setInfo(std::string const& text, cocos2d::ccColor3B colour) {
        if (!m_info) return;
        m_info->setString(text.c_str());
        m_info->setColor(colour);
        m_info->setVisible(!text.empty());
    }

    // A message that survives the periodic refresh for a few seconds.
    void showInfo(std::string const& text, cocos2d::ccColor3B colour) {
        setInfo(text, colour);
        m_noticeTimer = 3.f;
    }

    void refreshRelayHint() {
        if (!m_relay) return;

        auto host = relayHost(currentRelay());
        if (host.empty()) {
            m_relay->setString("No relay - press Server setup");
            m_relay->setColor(kRed);
        } else if (isLoopback(host)) {
            m_relay->setString("This PC only - press Server setup");
            m_relay->setColor(kGold);
        } else {
            m_relay->setString(("Relay: " + clip(host, 24)).c_str());
            m_relay->setColor(kMuted);
        }
    }

    void refresh() {
        if (!m_session) return;

        auto state = m_session->state();
        bool idle = state == Session::State::Idle || state == Session::State::Failed;

        if (m_idle) m_idle->setVisible(idle);
        if (m_sessionPage) m_sessionPage->setVisible(!idle);

        if (idle) {
            refreshIdle(state);
        } else {
            refreshSession(state);
        }
    }

    void refreshIdle(Session::State state) {
        if (m_noticeTimer <= 0.f) {
            if (state == Session::State::Failed) {
                auto error = m_session->error();
                setInfo(error.empty() ? "Not connected." : error, kRed);
            } else if (m_pastedCode) {
                setInfo("Code pasted from your clipboard - press Join.", kGold);
            } else {
                setInfo("", kMuted);
            }
        }

        bool rejoin = validCode(savedCode());
        if (m_rejoinBtn) m_rejoinBtn->setVisible(rejoin);
        if (m_browseBtn) m_browseBtn->setPositionX(rejoin ? -104.f : 0.f);
        refreshRelayHint();
    }

    void refreshSession(Session::State state) {
        auto code = m_session->code();
        bool host = m_session->isHost();
        bool mismatch = m_session->hasPendingMismatch();

        if (m_codeLabel) m_codeLabel->setString(spacedOut(code).c_str());
        if (m_copyBtn) m_copyBtn->setVisible(!code.empty());

        if (m_roomLabel) {
            auto title = m_session->roomTitle();
            m_roomLabel->setString(title.empty() ? "" : clip(title, 30).c_str());
            m_roomLabel->setVisible(!title.empty());
        }

        // The host's next step is sending the code, so save them the tap.
        if (state == Session::State::Active && host && !code.empty() && m_closeWhenActive && !m_autoCopied) {
            m_autoCopied = true;
            if (clipboard::write(code)) {
                Notification::create("Code copied - send it to your friend", NotificationIcon::Success)->show();
            }
        }

        std::string caption;
        std::string status;
        cocos2d::ccColor3B statusColour = kMuted;

        switch (state) {
            case Session::State::Connecting:
                caption = m_session->status().rfind("Creating", 0) == 0
                    ? "Creating your session..."
                    : "Joining the session...";
                status = "Talking to the relay...";
                break;
            case Session::State::WaitingForHost:
                caption = host ? "Send this code to a friend" : "Waiting for the host";
                status = mismatch ? "Your level differs from the host's" : "Downloading the level...";
                break;
            case Session::State::Active:
                caption = host ? "Send this code to a friend" : "You're in";
                if (m_session->members().size() > 1) {
                    status = "You're building together";
                    statusColour = kGreen;
                } else {
                    status = host ? "Waiting for a friend to join" : "Waiting for the host...";
                }
                break;
            default:
                break;
        }

        if (m_caption) m_caption->setString(caption.c_str());
        if (m_statusLabel) {
            if (!mismatch && state == Session::State::WaitingForHost) {
                auto text = m_session->status();
                if (text.rfind("downloading level", 0) == 0) status = text;
            }
            m_statusLabel->setString(status.c_str());
            m_statusLabel->setColor(statusColour);
        }

        if (m_membersLabel) {
            auto text = memberList();
            m_membersLabel->setString(text.c_str());
        }

        // Member names change height, so the page is measured every refresh.
        layoutSessionPage();
    }

    std::string memberList() const {
        std::string text;
        int shown = 0;

        for (auto const& member : m_session->members()) {
            if (shown++ >= 3) {
                text += "\n";
                text += fmt::format("and {} more", static_cast<int>(m_session->members().size()) - 3);
                break;
            }

            if (!text.empty()) text += "\n";
            text += member.name.empty() ? "Player" : member.name;
            if (member.id == m_session->clientId()) text += " (you)";
            if (member.id == m_session->hostId()) text += " (host)";
        }

        if (text.empty()) text = "Just you so far";
        return text;
    }

    std::shared_ptr<Session> m_session;
    cocos2d::CCNode* m_idle = nullptr;
    cocos2d::CCNode* m_sessionPage = nullptr;
    cocos2d::CCLabelBMFont* m_codeLabel = nullptr;
    cocos2d::CCLabelBMFont* m_roomLabel = nullptr;
    cocos2d::CCLabelBMFont* m_caption = nullptr;
    cocos2d::CCLabelBMFont* m_membersLabel = nullptr;
    cocos2d::CCLabelBMFont* m_statusLabel = nullptr;
    cocos2d::CCLabelBMFont* m_info = nullptr;
    cocos2d::CCLabelBMFont* m_guide = nullptr;
    cocos2d::CCLabelBMFont* m_relay = nullptr;
    geode::TextInput* m_codeInput = nullptr;
    geode::Button* m_rejoinBtn = nullptr;
    geode::Button* m_browseBtn = nullptr;
    geode::Button* m_copyBtn = nullptr;
    geode::Button* m_leaveBtn = nullptr;
    bool m_pastedCode = false;
    bool m_autoCopied = false;
    bool m_passwordPrompted = false;
    Session::State m_lastState = Session::State::Idle;
    bool m_closeWhenActive = false;
    bool m_closing = false;
    float m_noticeTimer = 0.f;
    float m_refreshCooldown = 0.f;
};

}  // namespace

void openWindow(std::shared_ptr<Session> session) {
    if (!session) return;

    if (onScene(kWindowID)) return;

    if (auto* popup = LivePopup::create(std::move(session))) {
        popup->show();
    }
}

void install(EditorUI* editor, LevelEditorLayer* level) {
    if (!editor || !level) return;
    if (editor->getChildByID(kOverlayID)) return;

    auto session = Session::ensure();
    session->attach(editor, level);

    // The relay doubles as the update source. Checking when the editor opens
    // means a new build installs itself while the player builds, not at launch.
    update::checkForUpdates();

    if (auto* overlay = LiveOverlay::create(session, editor, level)) {
        editor->addChild(overlay, 999);
    }
}

}  // namespace liveedit::ui
