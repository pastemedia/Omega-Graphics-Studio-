// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/workers/worker_protocol.hpp"

#include "omega/foundation/uuid.hpp"

namespace omega::workers {

JsonValue WorkerRequest::to_json() const {
    JsonValue obj = JsonValue::make_object();
    obj["protocol"] = static_cast<uint64_t>(protocol);
    obj["job_id"] = job_id;
    obj["document_id"] = uuid_to_string(document_id);
    obj["base_revision"] = base_revision;
    obj["engine"] = engine;
    obj["operation"] = operation;
    JsonValue in_obj = JsonValue::make_object();
    in_obj["asset"] = input_asset_ref;
    in_obj["sha256"] = input_sha256;
    obj["input"] = std::move(in_obj);
    obj["parameters"] = parameters;
    JsonValue out_obj = JsonValue::make_object();
    out_obj["preserve_source"] = preserve_source;
    obj["output"] = std::move(out_obj);
    return obj;
}

Result<WorkerRequest> WorkerRequest::from_json(const JsonValue& obj) {
    if (!obj.is_object()) {
        return Error{ErrorCode::ParseError, "Worker request must be a JSON object"};
    }
    const auto* proto = obj.find("protocol");
    if (!proto || proto->as_uint64(0) != 1) {
        return Error{ErrorCode::Unsupported, "Unsupported worker protocol version"};
    }
    WorkerRequest req;
    req.protocol = 1;
    if (const auto* j = obj.find("job_id"); j && j->is_string()) req.job_id = j->as_string();
    if (const auto* d = obj.find("document_id"); d && d->is_string()) {
        if (auto uid = uuid_from_string(d->as_string())) {
            req.document_id = *uid;
        }
    }
    if (const auto* r = obj.find("base_revision")) req.base_revision = r->as_uint64(0);
    if (const auto* e = obj.find("engine"); e && e->is_string()) req.engine = e->as_string();
    if (const auto* o = obj.find("operation"); o && o->is_string()) req.operation = o->as_string();
    if (const auto* in_obj = obj.find("input"); in_obj && in_obj->is_object()) {
        if (const auto* a = in_obj->find("asset"); a && a->is_string()) req.input_asset_ref = a->as_string();
        if (const auto* h = in_obj->find("sha256"); h && h->is_string()) req.input_sha256 = h->as_string();
    }
    if (const auto* p = obj.find("parameters"); p && p->is_object()) req.parameters = *p;
    if (const auto* out_obj = obj.find("output"); out_obj && out_obj->is_object()) {
        if (const auto* ps = out_obj->find("preserve_source")) req.preserve_source = ps->as_bool(true);
    }
    return req;
}

ScopedJobDir::ScopedJobDir(const std::string& job_id) {
    const std::string nonce = uuid_to_string(generate_uuid_v4()).substr(0, 8);
    dir_ = std::filesystem::temp_directory_path() / ("omega-job-" + job_id + "-" + nonce);
    std::error_code ec;
    std::filesystem::create_directories(dir_, ec);
#ifndef _WIN32
    std::filesystem::permissions(dir_, std::filesystem::perms::owner_all,
                                 std::filesystem::perm_options::replace, ec);
#endif
}

ScopedJobDir::~ScopedJobDir() {
    std::error_code ec;
    std::filesystem::remove_all(dir_, ec);
}

Result<void> WorkerCommitter::commit_if_fresh(doc::Document& doc,
                                              history::CommandDispatcher& dispatcher,
                                              doc::Revision base_revision,
                                              std::unique_ptr<cmd::ICommand> command,
                                              const CancellationToken* cancel) {
    if (cancel && cancel->is_cancelled()) {
        return Error{ErrorCode::Cancelled, "Worker job was cancelled before commit"};
    }
    if (doc.revision != base_revision) {
        return Error{ErrorCode::StaleRevision,
                     "Stale worker result rejected (base_revision mismatch)"};
    }
    return dispatcher.dispatch(doc, std::move(command), /*allow_coalesce=*/false);
}

} // namespace omega::workers
