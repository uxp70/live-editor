#pragma once

#include <Geode/Geode.hpp>

#include <memory>

#include "Session.hpp"

namespace liveedit::ui {

// Adds the Live Editor button/overlay to the given editor and binds the
// session to it.
void install(EditorUI* editor, LevelEditorLayer* level);

// Opens the session window (used by the overlay's button).
void openWindow(std::shared_ptr<Session> session);

}  // namespace liveedit::ui
