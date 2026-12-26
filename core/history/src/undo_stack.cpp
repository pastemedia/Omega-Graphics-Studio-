// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/history/undo_stack.hpp"

namespace omega::history {

void UndoStack::reset(const Uuid& document_id) {
    undo_stack_.clear();
    redo_stack_.clear();
    document_id_ = document_id;
    saved_position_.reset();
}

void UndoStack::push_executed(const Uuid& document_id, std::unique_ptr<cmd::ICommand> command, bool allow_coalesce) {
    if (document_id_ != document_id) reset(document_id);
    redo_stack_.clear();
    // A new branch discards any save point that lived in the redo list.
    if(saved_position_ && *saved_position_>undo_stack_.size())saved_position_.reset();
    if (allow_coalesce && !at_saved_position() && !undo_stack_.empty() &&
        command->can_coalesce_with(*undo_stack_.back())) {
        undo_stack_.back()->coalesce_from(*command);
        return;
    }
    undo_stack_.push_back(std::move(command));
    if (undo_stack_.size() > max_entries_) {
        undo_stack_.erase(undo_stack_.begin());
        if(saved_position_==0)saved_position_.reset();
        else if(saved_position_)--*saved_position_;
    }
}

Result<void> UndoStack::undo(doc::Document& doc) {
    if (undo_stack_.empty()) {
        return Error{ErrorCode::NotFound, "Nothing to undo"};
    }
    if (document_id_ != doc.id) {
        return Error{ErrorCode::InvalidArgument, "History belongs to another document"};
    }
    auto cmd_ptr = std::move(undo_stack_.back());
    undo_stack_.pop_back();
    cmd_ptr->undo(doc);
    ++doc.revision;
    redo_stack_.push_back(std::move(cmd_ptr));
    if(on_commit)on_commit(doc);
    return {};
}

Result<void> UndoStack::redo(doc::Document& doc) {
    if (redo_stack_.empty()) {
        return Error{ErrorCode::NotFound, "Nothing to redo"};
    }
    if (document_id_ != doc.id) {
        return Error{ErrorCode::InvalidArgument, "History belongs to another document"};
    }
    auto cmd_ptr = std::move(redo_stack_.back());
    redo_stack_.pop_back();
    cmd_ptr->execute(doc);
    ++doc.revision;
    undo_stack_.push_back(std::move(cmd_ptr));
    if(on_commit)on_commit(doc);
    return {};
}

std::size_t UndoStack::estimated_memory_bytes() const noexcept {
    std::size_t total = 0;
    for (const auto& c : undo_stack_) {
        total += c->estimated_memory_bytes();
    }
    for (const auto& c : redo_stack_) {
        total += c->estimated_memory_bytes();
    }
    return total;
}

Result<void> CommandDispatcher::dispatch(doc::Document& doc,
                                         std::unique_ptr<cmd::ICommand> command,
                                         bool allow_coalesce) {
    if (!command) {
        return Error{ErrorCode::InvalidArgument, "Null command"};
    }
    if (const auto expected = command->expected_revision();
        expected.has_value() && *expected != doc.revision) {
        return Error{ErrorCode::StaleRevision, "Document revision mismatch"};
    }
    if (auto r = command->validate(doc); !r) {
        return r;
    }
    const std::string cmd_name = command->name();
    const std::string wal_payload = journal_ ? command->serialize_wal_payload().dump() : std::string{};
    command->execute(doc);
    ++doc.revision;
    if (auto inv = doc.validate_invariants(); !inv) {
        command->undo(doc);
        --doc.revision;
        return inv;
    }
    history_.push_executed(doc.id, std::move(command), allow_coalesce);
    if(history_.on_commit)history_.on_commit(doc);
    if (journal_) {
        (void)journal_->append(WalRecord{doc.revision, cmd_name, wal_payload});
    }
    return {};
}

} // namespace omega::history
