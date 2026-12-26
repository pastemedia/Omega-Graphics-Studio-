// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/commands/commands.hpp"
#include "omega/history/recovery_journal.hpp"

#include <memory>
#include <functional>
#include <optional>
#include <vector>

namespace omega::history {

class UndoStack {
public:
    explicit UndoStack(std::size_t max_entries = 200) : max_entries_(max_entries) {}

    std::function<void(const doc::Document&)> on_commit;
    void reset(const Uuid& document_id);
    void mark_saved(const Uuid& id) {
        if(document_id_!=id)reset(id);
        saved_position_=undo_stack_.size();
    }
    [[nodiscard]] bool at_saved_position() const {return saved_position_==undo_stack_.size();}
    void push_executed(const Uuid& document_id, std::unique_ptr<cmd::ICommand> command, bool allow_coalesce);
    Result<void> undo(doc::Document& doc);
    Result<void> redo(doc::Document& doc);

    [[nodiscard]] std::vector<std::string> undo_names() const {
        std::vector<std::string> names;
        for (auto i=undo_stack_.rbegin(); i!=undo_stack_.rend(); ++i) names.push_back((*i)->name());
        return names;
    }
    [[nodiscard]] bool can_undo() const noexcept { return !undo_stack_.empty(); }
    [[nodiscard]] bool can_redo() const noexcept { return !redo_stack_.empty(); }
    [[nodiscard]] std::size_t undo_count() const noexcept { return undo_stack_.size(); }
    [[nodiscard]] std::size_t redo_count() const noexcept { return redo_stack_.size(); }
    [[nodiscard]] std::size_t estimated_memory_bytes() const noexcept;

private:
    std::optional<Uuid> document_id_;
    std::optional<std::size_t> saved_position_;
    std::size_t max_entries_;
    std::vector<std::unique_ptr<cmd::ICommand>> undo_stack_;
    std::vector<std::unique_ptr<cmd::ICommand>> redo_stack_;
};

class CommandDispatcher {
public:
    explicit CommandDispatcher(UndoStack& history, RecoveryJournal* journal = nullptr)
        : history_(history), journal_(journal) {}

    Result<void> dispatch(doc::Document& doc, std::unique_ptr<cmd::ICommand> command,
                          bool allow_coalesce = true);

private:
    UndoStack& history_;
    RecoveryJournal* journal_ = nullptr;
};

} // namespace omega::history
