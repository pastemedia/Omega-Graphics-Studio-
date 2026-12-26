// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/recovery/session_recovery.hpp"

#include "omega/commands/commands.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/foundation/json.hpp"

#include <fstream>
#include <algorithm>
#include <charconv>
#include <sstream>

namespace omega::recovery {

namespace {

Transform2d parse_transform(const JsonValue* v) {
    if (!v || !v->is_array() || v->as_array().size() < 6) {
        return Transform2d::identity();
    }
    const auto& a = v->as_array();
    return Transform2d{a[0].as_number(1.0), a[1].as_number(0.0), a[2].as_number(0.0),
                       a[3].as_number(1.0), a[4].as_number(0.0), a[5].as_number(0.0)};
}

Rect2d parse_rect(const JsonValue* v) {
    if (!v || !v->is_object()) {
        return Rect2d{};
    }
    return Rect2d{v->find("x") ? v->find("x")->as_number(0.0) : 0.0,
                  v->find("y") ? v->find("y")->as_number(0.0) : 0.0,
                  v->find("w") ? v->find("w")->as_number(0.0) : 0.0,
                  v->find("h") ? v->find("h")->as_number(0.0) : 0.0};
}

doc::ColorRgba parse_color(const JsonValue* v) {
    if (!v || !v->is_array() || v->as_array().size() < 4) {
        return doc::ColorRgba{1.0f, 1.0f, 1.0f, 1.0f};
    }
    const auto& a = v->as_array();
    return doc::ColorRgba{static_cast<float>(a[0].as_number(1.0)),
                          static_cast<float>(a[1].as_number(1.0)),
                          static_cast<float>(a[2].as_number(1.0)),
                          static_cast<float>(a[3].as_number(1.0))};
}

void replay_wal_record(doc::Document& doc, const history::WalRecord& rec) {
    auto parsed = JsonValue::parse(rec.payload_json);
    if (!parsed || !parsed.value().is_object()) {
        return;
    }
    const JsonValue& p = parsed.value();
    const JsonValue* op_v = p.find("op");
    if (!op_v || !op_v->is_string()) {
        return;
    }
    const std::string& op = op_v->as_string();

    if (op == "set_transform") {
        const auto* id_v = p.find("id");
        if (id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                cmd::SetLayerTransformCommand c(*uid, parse_transform(p.find("transform")));
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "set_opacity") {
        const auto* id_v = p.find("id");
        const auto* op_val = p.find("opacity");
        if (id_v && id_v->is_string() && op_val) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                cmd::SetLayerOpacityCommand c(*uid, static_cast<float>(op_val->as_number(1.0)));
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "reorder_layer") {
        const auto* id_v = p.find("id");
        const auto* idx_v = p.find("new_index");
        if (id_v && id_v->is_string() && idx_v) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                cmd::ReorderLayerCommand c(*uid, static_cast<std::size_t>(idx_v->as_uint64(0)));
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "flip_layer") {
        const auto* id_v = p.find("id");
        if (id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                const bool h = p.find("horizontal") ? p.find("horizontal")->as_bool(true) : true;
                const double px = p.find("pivot_x") ? p.find("pivot_x")->as_number(0.0) : 0.0;
                const double py = p.find("pivot_y") ? p.find("pivot_y")->as_number(0.0) : 0.0;
                cmd::FlipLayerCommand c(*uid, h, px, py);
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "add_artboard") {
        doc::Artboard ab;
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) ab.id = *uid;
        }
        if (const auto* n = p.find("name"); n && n->is_string()) ab.name = n->as_string();
        ab.bounds = parse_rect(p.find("bounds"));
        ab.background = parse_color(p.find("background"));
        cmd::AddArtboardCommand c(std::move(ab));
        if (c.validate(doc)) {
            c.execute(doc);
        }
    } else if (op == "remove_artboard") {
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                cmd::RemoveArtboardCommand c(*uid);
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "add_guide") {
        doc::Guide g;
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) g.id = *uid;
        }
        if (const auto* ov = p.find("orientation"); ov && ov->is_string()) {
            g.orientation = (ov->as_string() == "horizontal") ? doc::GuideOrientation::Horizontal
                                                              : doc::GuideOrientation::Vertical;
        }
        if (const auto* pos = p.find("position")) g.position = pos->as_number(0.0);
        if (const auto* lk = p.find("locked")) g.locked = lk->as_bool(false);
        cmd::AddGuideCommand c(std::move(g));
        if (c.validate(doc)) {
            c.execute(doc);
        }
    } else if (op == "move_guide") {
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                const double pos = p.find("position") ? p.find("position")->as_number(0.0) : 0.0;
                cmd::MoveGuideCommand c(*uid, pos);
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "remove_guide") {
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                cmd::RemoveGuideCommand c(*uid);
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    } else if (op == "crop_document") {
        cmd::CropDocumentCommand c(parse_rect(p.find("rect")));
        if (c.validate(doc)) {
            c.execute(doc);
        }
    } else if (op == "add_layer") {
        doc::Layer l;
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) l.common.id = *uid;
        }
        if (const auto* n = p.find("name"); n && n->is_string()) l.common.name = n->as_string();
        if (const auto* k = p.find("kind"); k && k->is_string()) {
            if (auto kind = doc::layer_kind_from_string(k->as_string())) l.common.kind = *kind;
        }
        if (const auto* opv = p.find("opacity")) l.common.opacity = static_cast<float>(opv->as_number(1.0));
        if (const auto* vis = p.find("visible")) l.common.visible = vis->as_bool(true);
        l.common.transform = parse_transform(p.find("transform"));
        std::optional<Uuid> parent;
        if (const auto* pid = p.find("parent_group_id"); pid && pid->is_string()) {
            parent = uuid_from_string(pid->as_string());
        }
        cmd::AddLayerCommand c(std::move(l), parent);
        if (c.validate(doc)) {
            c.execute(doc);
        }
    } else if (op == "remove_layer") {
        if (const auto* id_v = p.find("id"); id_v && id_v->is_string()) {
            if (auto uid = uuid_from_string(id_v->as_string())) {
                cmd::RemoveLayerCommand c(*uid);
                if (c.validate(doc)) {
                    c.execute(doc);
                }
            }
        }
    }

    if (rec.revision > doc.revision) {
        doc.revision = rec.revision;
    }
}

} // namespace

SessionRecoveryManager::SessionRecoveryManager(std::filesystem::path recovery_root_dir)
    : root_dir_(std::move(recovery_root_dir)) {}

std::filesystem::path SessionRecoveryManager::session_dir_for(const Uuid& doc_id) const {
    return root_dir_ / uuid_to_string(doc_id);
}

history::RecoveryJournal SessionRecoveryManager::journal_for(const Uuid& doc_id) const {
    return history::RecoveryJournal(session_dir_for(doc_id) / "session.wal");
}

namespace {
struct Generation {
    uint64_t sequence;
    doc::Revision revision;
    std::filesystem::path path;
};
bool regular(const std::filesystem::path& path){
    std::error_code ec;
    return std::filesystem::is_regular_file(std::filesystem::symlink_status(path,ec));
}

// Save order is independent of revision after a rollback. An interrupted metadata
// update cannot hide a complete snapshot or promote an unfinished staging file.
std::vector<Generation> generations(const std::filesystem::path& dir){
    std::vector<Generation> result;
    std::error_code ec;
    for(std::filesystem::directory_iterator it(dir,ec),end;!ec&&it!=end;it.increment(ec)){
        auto path=it->path();
        const auto raw=path.filename().u8string();
        std::string name(raw.begin(),raw.end());
        if(!name.starts_with("checkpoint-")||!name.ends_with(".ogd")||name.size()<=15)continue;
        auto last=name.data()+name.size()-4;
        uint64_t sequence{};
        auto order=std::from_chars(name.data()+11,last,sequence);
        if(order.ec!=std::errc{}||order.ptr==last||*order.ptr!='-')continue;
        doc::Revision rev{};
        auto parsed=std::from_chars(order.ptr+1,last,rev);
        if(parsed.ec==std::errc{}&&parsed.ptr==last&&regular(path))result.push_back({sequence,rev,path});
    }
    std::sort(result.begin(),result.end(),[](const auto& a,const auto& b){return a.sequence>b.sequence;});
    if(regular(dir/"checkpoint.ogd"))result.push_back({0,0,dir/"checkpoint.ogd"});
    return result;
}

Result<void> write_generation(const doc::Document& doc,const std::filesystem::path& dir){
    std::error_code ec;
    std::filesystem::create_directories(dir,ec);
    if(ec||std::filesystem::is_symlink(dir,ec))
        return Error{ErrorCode::IoError,"Cannot create a private recovery directory"};
    auto files=generations(dir);
    // Repeating a checkpoint without an edit must not evict the prior state.
    const bool repeat=!files.empty()&&files.front().sequence&&files.front().revision==doc.revision;
    const auto sequence=files.empty()?uint64_t{1}:files.front().sequence+(repeat?0:1);
    if(!sequence)return Error{ErrorCode::IoError,"Recovery sequence exhausted"};
    auto path=dir/("checkpoint-"+std::to_string(sequence)+"-"+std::to_string(doc.revision)+".ogd");
    if(auto r=formats::save_ogd(doc,path,formats::SavePurpose::Recovery);!r)return r;
    for(size_t i=repeat?2:1;i<files.size();++i)std::filesystem::remove(files[i].path,ec);
    return {};
}
}

Result<std::filesystem::path> SessionRecoveryManager::begin_session(
    const doc::Document& doc, const std::filesystem::path& original_ogd_path) {
    const auto dir=session_dir_for(doc.id);
    if(auto r=write_generation(doc,dir);!r)return r.error();
    JsonValue meta=JsonValue::make_object();
    meta["document_id"]=uuid_to_string(doc.id);
    meta["title"]=doc.title;
    const auto path_utf8=original_ogd_path.u8string();
    meta["original_ogd_path"]=std::string(path_utf8.begin(),path_utf8.end());
    meta["checkpoint_revision"]=doc.revision;
    const std::string str=meta.dump(2);
    if(auto r=formats::atomic_write_file(dir/"session.json",
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(str.data()),str.size()));!r)return r.error();
    if(auto r=journal_for(doc.id).checkpoint_and_truncate();!r)return r.error();
    return dir/"session.wal";
}

Result<void> SessionRecoveryManager::checkpoint(const doc::Document& doc) {
    if(auto r=write_generation(doc,session_dir_for(doc.id));!r)return r;
    return journal_for(doc.id).checkpoint_and_truncate();
}

Result<void> SessionRecoveryManager::end_session_clean(const Uuid& doc_id) {
    std::error_code ec;
    std::filesystem::remove_all(session_dir_for(doc_id),ec);
    if(ec)return Error{ErrorCode::IoError,"Could not remove the recovery session"};
    return {};
}

std::vector<RecoveredSessionInfo> SessionRecoveryManager::scan_incomplete_sessions() const {
    std::vector<RecoveredSessionInfo> out;
    std::error_code ec;
    for(std::filesystem::directory_iterator it(root_dir_,ec),end;!ec&&it!=end;it.increment(ec)){
        std::error_code err;
        if(!std::filesystem::is_directory(it->symlink_status(err)))continue;
        auto dir=it->path();
        auto raw=dir.filename().u8string();
        auto id=uuid_from_string(std::string(raw.begin(),raw.end()));
        if(!id||dir!=session_dir_for(*id))continue;
        auto files=generations(dir);
        if(files.empty()&&!regular(dir/"typing.ogd"))continue;
        RecoveredSessionInfo info;
        info.session_dir=dir;info.document_id=*id;info.wal_path=dir/"session.wal";
        info.title="Recovered artwork";
        info.checkpoint_path=files.empty()?dir/"checkpoint.ogd":files.front().path;
        if(files.size()>1)info.previous_path=files[1].path;
        const auto sj=dir/"session.json";
        if(regular(sj)&&std::filesystem::file_size(sj,err)<=1024*1024){
            std::ifstream input(sj);
            std::ostringstream data;data<<input.rdbuf();
            auto meta=JsonValue::parse(data.str());
            if(meta&&meta.value().is_object()){
                auto& j=meta.value();
                auto* key=j.find("document_id");
                if(key&&key->is_string()&&key->as_string()==uuid_to_string(*id)){
                    if(auto* t=j.find("title");t&&t->is_string())info.title=t->as_string();
                    if(auto* path=j.find("original_ogd_path");path&&path->is_string())
                        info.original_ogd_path=std::filesystem::u8path(path->as_string());
                    if(auto* rev=j.find("checkpoint_revision"))info.checkpoint_revision=rev->as_uint64(0);
                }
            }
        }
        if(!files.empty()&&files.front().path.filename()!="checkpoint.ogd")
            info.checkpoint_revision=files.front().revision;
        out.push_back(std::move(info));
    }
    return out;
}

Result<doc::Document> SessionRecoveryManager::recover_session(
    const RecoveredSessionInfo& info,bool* used_previous) const {
    if(used_previous)*used_previous=false;
    auto read=[&](const std::filesystem::path& path)->Result<doc::Document>{
        if(!regular(path)||path.parent_path()!=session_dir_for(info.document_id))
            return Error{ErrorCode::IoError,"Missing recovery checkpoint"};
        auto loaded=formats::load_ogd(path);
        if(!loaded)return loaded.error();
        if(path==info.checkpoint_path&&path.filename()!="checkpoint.ogd"&&
           loaded.value().revision!=info.checkpoint_revision)
            return Error{ErrorCode::IntegrityError,"Recovery revision mismatch"};
        if(loaded.value().id!=info.document_id)
            return Error{ErrorCode::IntegrityError,"Recovery copy belongs to another document"};
        if(auto valid=loaded.value().validate_invariants();!valid)return valid.error();
        return std::move(loaded.value());
    };
    auto loaded=read(info.checkpoint_path);
    if(!loaded){
        if(info.previous_path.empty())return loaded.error();
        // A journal written against a newer base is unsafe to replay here.
        auto previous=read(info.previous_path);
        if(previous&&used_previous)*used_previous=true;
        return previous;
    }
    auto doc=std::move(loaded.value());
    if(regular(info.wal_path)){
        history::RecoveryJournal wal(info.wal_path);
        auto records=wal.read_valid_records();
        if(records)for(const auto& rec:records.value())
            if(rec.revision>doc.revision)replay_wal_record(doc,rec);
    }
    if(auto inv=doc.validate_invariants();!inv)return inv.error();
    return doc;
}

} // namespace omega::recovery
