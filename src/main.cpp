#include <Geode/Geode.hpp>
#include <Geode/modify/EditorUI.hpp>

#include "game/Session.hpp"
#include "game/SessionUi.hpp"

using namespace geode::prelude;

// Create the session object once so its async callbacks never outlive the
// module's statics.
$on_mod(Loaded) {
    liveedit::Session::ensure();
}

// Attach the Live Editor overlay to every level editor instance.
class $modify(LiveEditorUI, EditorUI) {
    bool init(LevelEditorLayer* editorLayer) {
        if (!EditorUI::init(editorLayer)) return false;

        liveedit::ui::install(this, editorLayer);

        return true;
    }
};
