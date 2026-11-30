// Undo and redo for the stage the Studio has open (ADR-017 section 3).
//
// Every change a tool makes is an EditCommand: an object that knows how to apply itself and how to take itself back.
// A brush stroke is ONE command (it keeps the pixels it touched, before and after), so one Ctrl+Z undoes the whole
// stroke. EditHistory runs the commands, keeps the two stacks and the `dirty` flag (unsaved changes).
#ifndef DW3_STUDIO_EDIT_HISTORY_H
#define DW3_STUDIO_EDIT_HISTORY_H

#include <memory>
#include <vector>

struct StageView;

class EditCommand {
public:
    virtual ~EditCommand() {}
    // Does the change to the stage. Called by EditHistory::run and again by redo; it must give the same result both times.
    virtual void apply(StageView &v) = 0;
    // Takes the change back, leaving the stage exactly as it was before apply.
    virtual void revert(StageView &v) = 0;
    // What the Edit menu shows after "Undo ": "move spawn s1".
    virtual const char *label() const = 0;
};

class EditHistory {
public:
    // Applies the command and puts it on the undo stack. A new change drops whatever could still be redone.
    void run(StageView &v, std::unique_ptr<EditCommand> c);
    void undo(StageView &v);
    void redo(StageView &v);

    bool canUndo() const { return !undoStack.empty(); }
    bool canRedo() const { return !redoStack.empty(); }
    // How many commands can be undone: a dialog notes it when it opens and undoes back to it for "Discard changes".
    int undoDepth() const { return static_cast<int>(undoStack.size()); }
    const char *undoLabel() const { return undoStack.empty() ? "" : undoStack.back()->label(); }
    const char *redoLabel() const { return redoStack.empty() ? "" : redoStack.back()->label(); }

    // True when the stage differs from what is on disk: clear after a load and a save, set by any applied command.
    // Undoing back to the saved point makes it clear again.
    bool dirty() const { return savedDepth != static_cast<int>(undoStack.size()); }
    void markClean() { savedDepth = static_cast<int>(undoStack.size()); serial_++; }

    // Counts every run, undo, redo and save: a panel that derives something from the stage (the Flags panel) rebuilds it when this changes.
    int serial() const { return serial_; }

private:
    std::vector<std::unique_ptr<EditCommand>> undoStack, redoStack;
    int serial_ = 0;
    int savedDepth = 0; // size of the undo stack when the stage was last loaded or saved; -1 when no state of the stack is that
};

#endif
