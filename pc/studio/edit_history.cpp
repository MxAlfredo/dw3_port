// Undo and redo; see edit_history.h.
#include "edit_history.h"

#include "stage_view.h"

void EditHistory::run(StageView &v, std::unique_ptr<EditCommand> c) {
    if (v.readOnly) return; // an original stage is never changed: the tools and the Inspector are disabled, this is the last line
    c->apply(v);
    if (savedDepth > static_cast<int>(undoStack.size())) savedDepth = -1; // the saved state was in the redo branch that is dropped
    redoStack.clear();
    undoStack.push_back(std::move(c));
    serial_++;
    revalidateStage(v);
}

void EditHistory::undo(StageView &v) {
    if (undoStack.empty()) return;
    std::unique_ptr<EditCommand> c = std::move(undoStack.back());
    undoStack.pop_back();
    c->revert(v);
    redoStack.push_back(std::move(c));
    serial_++;
    revalidateStage(v);
}

void EditHistory::redo(StageView &v) {
    if (redoStack.empty()) return;
    std::unique_ptr<EditCommand> c = std::move(redoStack.back());
    redoStack.pop_back();
    c->apply(v);
    undoStack.push_back(std::move(c));
    serial_++;
    revalidateStage(v);
}
