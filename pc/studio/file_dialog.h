// The system's file picker (tinyfd: zenity or kdialog on Linux, the native one elsewhere) on a worker thread.
// tinyfd blocks until the user answers. On the main thread that stopped the Studio's window from answering the desktop, which then
// offered to force-quit it. Here the main loop keeps running: fileDialogPump() hands the chosen path to the caller's function on the
// main thread, and while a picker is open the Studio ignores its own input and shows a veil saying where to look.
#ifndef DW3_STUDIO_FILE_DIALOG_H
#define DW3_STUDIO_FILE_DIALOG_H

#include <functional>
#include <string>
#include <vector>

enum class FileDialogKind { Open, Save };

struct FileDialogRequest {
    FileDialogKind kind = FileDialogKind::Open;
    std::string title;
    std::string start;                 // the folder or file the picker starts at ("" for its default)
    std::vector<std::string> patterns; // "*.png"
    std::string description;           // "PNG picture (.png)"
};

// Opens the picker. `onChosen` runs on the main thread, from fileDialogPump(), with the chosen path; it does not run when the
// user cancels. False (and nothing opens) while another picker is open or when the thread cannot start.
bool fileDialogOpen(const FileDialogRequest &req, std::function<void(const std::string &path)> onChosen);

// A picker is open.
bool fileDialogBusy();

// Once a frame on the main thread, before the UI is drawn: runs the function of a picker that has answered.
void fileDialogPump();

// Once a frame, after the UI: while a picker is open, dims the Studio and says the picker is waiting.
void fileDialogDrawVeil();

#endif
