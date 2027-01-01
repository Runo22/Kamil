#pragma once

#include "core/settings.h"

namespace kamil {

// All of Kamil's settings. New settings are added in settings_schema.cpp only.
const Schema& builtin_schema();

// The label of an Enum choice on the settings page ("auto" -> "Auto" / "Otomatik"), in the current
// UI language; the value itself when the schema gives no label.
std::string choice_title(const SettingDef& def, const std::string& value);

namespace keys {
inline constexpr const char* kLanguage = "general.language";
inline constexpr const char* kHotkey = "general.hotkey";
inline constexpr const char* kStartWithWindows = "general.start_with_windows";
inline constexpr const char* kRememberQuery = "general.remember_last_query";
inline constexpr const char* kHideOnFocusLoss = "general.hide_on_focus_loss";
inline constexpr const char* kNotifications = "general.notifications";

inline constexpr const char* kTheme = "appearance.theme";
inline constexpr const char* kAccent = "appearance.accent";
inline constexpr const char* kWidth = "appearance.width";
inline constexpr const char* kMaxRows = "appearance.max_rows";
inline constexpr const char* kFontSize = "appearance.font_size";
inline constexpr const char* kPosition = "appearance.position";
inline constexpr const char* kAnimations = "appearance.animations";
inline constexpr const char* kFooter = "appearance.footer";
inline constexpr const char* kPreview = "appearance.preview";

inline constexpr const char* kMaxResults = "search.max_results";
inline constexpr const char* kShowFrequent = "search.show_frequent_when_empty";
inline constexpr const char* kExcludeApps = "search.exclude_apps";
inline constexpr const char* kAliases = "search.aliases";
inline constexpr const char* kFolderPriority = "search.folder_priority";
inline constexpr const char* kSearchFolders = "search.folders";
inline constexpr const char* kProjectFiles = "search.project_files";
inline constexpr const char* kHomeFolder = "search.user_folder";
inline constexpr const char* kExcludeDirs = "search.exclude_dirs";
inline constexpr const char* kLastDirs = "search.last_dirs";
inline constexpr const char* kMaxFiles = "search.max_files";
inline constexpr const char* kIgnore = "search.ignore";
inline constexpr const char* kGitignore = "search.gitignore";
inline constexpr const char* kLearning = "search.learning";
inline constexpr const char* kLearningHalfLife = "search.learning_half_life";
inline constexpr const char* kKnownFolders = "search.known_folders";
inline constexpr const char* kBookmarks = "search.bookmarks";
inline constexpr const char* kClipboardSuggestion = "search.clipboard_suggestion";

inline constexpr const char* kScriptAction = "scripts.default_action";
inline constexpr const char* kScriptEditor = "scripts.editor";
inline constexpr const char* kKeepConsole = "scripts.keep_console_open";
inline constexpr const char* kPython = "scripts.python";

inline constexpr const char* kDefaultVs = "dev.default_vs";
inline constexpr const char* kDevenvPath = "dev.devenv_path";
inline constexpr const char* kProjectRoots = "dev.project_roots";
inline constexpr const char* kScanDepth = "dev.scan_depth";
inline constexpr const char* kScanExclude = "dev.scan_exclude";
inline constexpr const char* kRepoAction = "dev.repo_action";
inline constexpr const char* kTerminal = "dev.terminal";
inline constexpr const char* kGitStatus = "dev.git_status";
inline constexpr const char* kBuildBeforeDebug = "dev.build_before_debug";
inline constexpr const char* kDefaultArgs = "dev.default_args";
inline constexpr const char* kVsConfigureCommand = "dev.vs_configure_command";
inline constexpr const char* kVsReconfigureCommand = "dev.vs_reconfigure_command";
inline constexpr const char* kVsWaitSeconds = "dev.vs_wait_seconds";
inline constexpr const char* kRunIn = "dev.run_in";
inline constexpr const char* kConsoleOnBuild = "dev.console_on_build";
inline constexpr const char* kConan = "dev.conan";
inline constexpr const char* kConanHome = "dev.conan_home";

// Applications
inline constexpr const char* kBringRunning = "apps.bring_running";
inline constexpr const char* kPathPrograms = "apps.path_programs";

// Remote connections (TeamViewer, Remote Desktop)
inline constexpr const char* kRemoteLan = "remote.lan";
inline constexpr const char* kRemoteShowState = "remote.show_state";
inline constexpr const char* kRemoteTeamViewerBase64 = "remote.teamviewer_base64";
inline constexpr const char* kRemoteDevices = "remote.devices";

// Custom commands (a top-level list)
inline constexpr const char* kCommands = "commands";
inline constexpr const char* kWorkspaces = "workspaces";

inline constexpr const char* kSpellLanguages = "spell.languages";
inline constexpr const char* kSpellPasteBack = "spell.paste_back";
inline constexpr const char* kSpellKeywords = "spell.keywords";
inline constexpr const char* kSpellGesture = "spell.copy_gesture";
inline constexpr const char* kSpellGestureExclude = "spell.gesture_exclude";
inline constexpr const char* kSpellHotkey = "spell.hotkey";

inline constexpr const char* kNoteKeywords = "notes.keywords";
inline constexpr const char* kNotesFile = "notes.file";
inline constexpr const char* kNotesWidget = "notes.widget";
inline constexpr const char* kNotesReminders = "notes.reminders";
inline constexpr const char* kNotesHotkey = "notes.hotkey";
}  // namespace keys

}  // namespace kamil
