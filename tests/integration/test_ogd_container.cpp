// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/document/document.hpp"
#include "omega/formats/ogd_format.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/history/undo_stack.hpp"

#include <filesystem>
#include <fstream>
#include <map>

int main() {
    using namespace omega;

    // 1. Mixed document .ogd save & reopen round trip with unknown-field preservation
    doc::Document doc;
    doc.title = "Roundtrip Project";
    doc.pixel_dimensions = {256, 256};
    doc.dpi_x = 300.0;
    doc.dpi_y = 300.0;
    doc.extra_metadata["future_flag"] = "preserve_me";

    history::UndoStack undo;
    history::CommandDispatcher dispatcher(undo);

    doc::Layer r;
    r.common.name = "Raster";
    r.common.kind = doc::LayerKind::Raster;
    r.raster.tiles.fill_rect(4, 4, 16, 16, doc::Rgba8{12, 180, 90, 255});
    const Uuid r_id = r.common.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(r))).ok());

    doc::Layer v;
    v.common.name = "Vector";
    v.common.kind = doc::LayerKind::Vector;
    doc::VectorPath vp;
    vp.move_to(10.0, 10.0);
    vp.line_to(100.0, 10.0);
    vp.line_to(100.0, 80.0);
    vp.close();
    vp.fill = doc::FillStyle{{0.8f, 0.2f, 0.1f, 1.0f}, doc::FillRule::NonZero};
    v.vector.paths.push_back(std::move(vp));
    const Uuid v_id = v.common.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(v))).ok());

    doc::Layer t;
    t.common.name = "Text";
    t.common.kind = doc::LayerKind::Text;
    t.text.text_utf8 = "Hello বাংলা ꯃꯩꯇꯩ";
    t.text.font_size_px = 28.0;
    t.text.inks.push_back({6, 21, {1,0,0,1}});
    const Uuid t_id = t.common.id;
    OMEGA_CHECK(dispatcher.dispatch(doc, std::make_unique<cmd::AddLayerCommand>(std::move(t))).ok());

    const auto ogd_path = std::filesystem::temp_directory_path() / "omega_roundtrip_test.ogd";
    std::filesystem::remove(ogd_path);
    OMEGA_CHECK(formats::save_ogd(doc, ogd_path).ok());

    auto reopened = formats::load_ogd(ogd_path);
    OMEGA_CHECK(reopened.ok());
    const auto& rd = reopened.value();
    OMEGA_CHECK(rd.title == "Roundtrip Project");
    OMEGA_CHECK(rd.layers.size() == 3);
    OMEGA_CHECK(rd.extra_metadata.find("future_flag")->as_string() == "preserve_me");
    OMEGA_CHECK(rd.find_layer(r_id)->raster.tiles.get_pixel(8, 8) == (doc::Rgba8{12, 180, 90, 255}));
    OMEGA_CHECK(rd.find_layer(v_id)->vector.paths.size() == 1);
    OMEGA_CHECK(rd.find_layer(t_id)->text.text_utf8 == "Hello বাংলা ꯃꯩꯇꯩ");
    const auto& rich=rd.find_layer(t_id)->text;
    OMEGA_CHECK(rich.inks.size()==1 && rich.ink_at(6).r==1 && rich.ink_at(20).r==1);
    OMEGA_CHECK(rich.ink_at(5).r==0 && rich.ink_at(21).r==0);

    // 2. Security: Zip-Slip path rejection
    OMEGA_CHECK(!formats::is_safe_archive_path("../evil.txt"));
    OMEGA_CHECK(!formats::is_safe_archive_path("/etc/passwd"));
    OMEGA_CHECK(!formats::is_safe_archive_path("C:\\Windows\\system32\\cmd.exe"));
    OMEGA_CHECK(!formats::is_safe_archive_path("layers/../../escape"));
    OMEGA_CHECK(formats::is_safe_archive_path("layers/raster/abc/0_0.tile"));

    // 3. Security: zip-bomb decompression quota rejection
    std::map<std::string, std::vector<uint8_t>> big_entries;
    big_entries["zeros.bin"] = std::vector<uint8_t>(200000, 0); // compresses tightly
    auto big_zip = formats::build_zip_bytes(big_entries);
    OMEGA_CHECK(big_zip.ok());
    formats::ZipSecurityLimits tight_limits;
    tight_limits.max_entry_uncompressed_bytes = 1024;
    auto bomb_res = formats::extract_zip_bytes(big_zip.value(), tight_limits);
    OMEGA_CHECK(!bomb_res.ok());
    OMEGA_CHECK(bomb_res.error().code == ErrorCode::ResourceLimit);

    // 4. Security: tampered SHA-256 manifest rejection
    std::ifstream in(ogd_path, std::ios::binary | std::ios::ate);
    const auto sz = in.tellg();
    in.seekg(0, std::ios::beg);
    std::vector<uint8_t> raw(static_cast<std::size_t>(sz));
    in.read(reinterpret_cast<char*>(raw.data()), sz);
    in.close();
    auto entries = formats::extract_zip_bytes(raw);
    OMEGA_CHECK(entries.ok());
    auto undeclared=entries.value();
    undeclared["unlisted.bin"]={1,2,3};
    auto unexpected=formats::build_zip_bytes(undeclared);
    OMEGA_CHECK(unexpected.ok());
    OMEGA_CHECK(formats::atomic_write_file(ogd_path,unexpected.value()).ok());
    OMEGA_CHECK(!formats::load_ogd(ogd_path));
    OMEGA_CHECK(!formats::build_zip_bytes({{std::string(65536,'a'),{1}}}));
    // Mutate document.json content without updating manifest.json
    entries.value()["document.json"].push_back(' ');
    auto tampered_zip = formats::build_zip_bytes(entries.value());
    OMEGA_CHECK(tampered_zip.ok());
    const auto tampered_path = std::filesystem::temp_directory_path() / "omega_tampered.ogd";
    OMEGA_CHECK(formats::atomic_write_file(tampered_path, tampered_zip.value()).ok());
    auto tampered_load = formats::load_ogd(tampered_path);
    OMEGA_CHECK(!tampered_load.ok());
    OMEGA_CHECK(tampered_load.error().code == ErrorCode::IntegrityError);

    std::filesystem::remove(ogd_path);
    std::filesystem::remove(tampered_path);
    return omega_test::finish("integration.ogd_container");
}
