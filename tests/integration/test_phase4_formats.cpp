// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/formats/document_exporter.hpp"
#include "omega/formats/ora_format.hpp"
#include "omega/formats/psd_format.hpp"
#include "omega/formats/zip_container.hpp"
#include "omega/workers/gegl_gimp_adapter.hpp"

#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <string>
#include <vector>

using namespace omega;

namespace {

void put_u8(std::vector<uint8_t>& b, uint8_t v) { b.push_back(v); }
void put_u16be(std::vector<uint8_t>& b, uint16_t v) {
    b.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
}
void put_i16be(std::vector<uint8_t>& b, int16_t v) { put_u16be(b, static_cast<uint16_t>(v)); }
void put_u32be(std::vector<uint8_t>& b, uint32_t v) {
    b.push_back(static_cast<uint8_t>((v >> 24U) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 16U) & 0xFFU));
    b.push_back(static_cast<uint8_t>((v >> 8U) & 0xFFU));
    b.push_back(static_cast<uint8_t>(v & 0xFFU));
}
void put_u64be(std::vector<uint8_t>& b, uint64_t v) {
    put_u32be(b, static_cast<uint32_t>((v >> 32U) & 0xFFFFFFFFU));
    put_u32be(b, static_cast<uint32_t>(v & 0xFFFFFFFFU));
}
void put_str(std::vector<uint8_t>& b, std::string_view s) {
    for (char c : s) b.push_back(static_cast<uint8_t>(c));
}

std::vector<uint8_t> build_test_psd() {
    std::vector<uint8_t> psd;
    // Header: 8BPS, v1, 6 zero bytes, 4 channels, 4x4, 8-bit, RGB(3)
    put_str(psd, "8BPS");
    put_u16be(psd, 1);
    for (int i = 0; i < 6; ++i) put_u8(psd, 0);
    put_u16be(psd, 4);
    put_u32be(psd, 4);
    put_u32be(psd, 4);
    put_u16be(psd, 8);
    put_u16be(psd, 3);

    // Color mode data (empty)
    put_u32be(psd, 0);

    // Image resources: DPI (0x03ED) = 300x300 + ICC presence (0x040F)
    std::vector<uint8_t> res;
    put_str(res, "8BIM");
    put_u16be(res, 0x03ED);
    put_u8(res, 0); put_u8(res, 0); // empty Pascal name padded to even
    put_u32be(res, 16);
    put_u32be(res, 300U * 65536U);
    put_u16be(res, 1); put_u16be(res, 1);
    put_u32be(res, 300U * 65536U);
    put_u16be(res, 1); put_u16be(res, 1);

    put_str(res, "8BIM");
    put_u16be(res, 0x040F);
    put_u8(res, 0); put_u8(res, 0);
    put_u32be(res, 4);
    put_str(res, "ICCP");

    put_u32be(psd, static_cast<uint32_t>(res.size()));
    psd.insert(psd.end(), res.begin(), res.end());

    // Build 3 layer records:
    //  0: divider end (lsct=3)
    //  1: "FX" raster layer (4x4 raw red, blend=mul , TySh + lfx2 warnings, luni UTF-16BE)
    //  2: Group open (lsct=1)
    auto make_extra = [](const std::string& pascal_name, const std::vector<uint8_t>& tagged) {
        std::vector<uint8_t> ex;
        put_u32be(ex, 0); // mask len
        put_u32be(ex, 0); // blending ranges len
        put_u8(ex, static_cast<uint8_t>(pascal_name.size()));
        put_str(ex, pascal_name);
        const std::size_t pad = (4U - ((pascal_name.size() + 1U) % 4U)) % 4U;
        for (std::size_t i = 0; i < pad; ++i) put_u8(ex, 0);
        ex.insert(ex.end(), tagged.begin(), tagged.end());
        return ex;
    };

    std::vector<uint8_t> div_tag;
    put_str(div_tag, "8BIM"); put_str(div_tag, "lsct"); put_u32be(div_tag, 4); put_u32be(div_tag, 3);
    std::vector<uint8_t> open_tag;
    put_str(open_tag, "8BIM"); put_str(open_tag, "lsct"); put_u32be(open_tag, 4); put_u32be(open_tag, 1);

    std::vector<uint8_t> fx_tag;
    // luni: "Hi" (UTF-16BE)
    put_str(fx_tag, "8BIM"); put_str(fx_tag, "luni"); put_u32be(fx_tag, 8);
    put_u32be(fx_tag, 2); put_u16be(fx_tag, 'H'); put_u16be(fx_tag, 'i');
    // TySh (empty stub to trigger warning)
    put_str(fx_tag, "8BIM"); put_str(fx_tag, "TySh"); put_u32be(fx_tag, 0);
    // lfx2 (empty stub to trigger warning)
    put_str(fx_tag, "8BIM"); put_str(fx_tag, "lfx2"); put_u32be(fx_tag, 0);

    std::vector<uint8_t> li;
    put_i16be(li, 3); // 3 layers

    auto append_rec = [&](int32_t w, int32_t h, const std::string& blend, uint8_t opacity,
                          const std::vector<uint8_t>& extra, uint32_t ch_len) {
        put_u32be(li, 0); put_u32be(li, 0);
        put_u32be(li, static_cast<uint32_t>(h)); put_u32be(li, static_cast<uint32_t>(w));
        put_u16be(li, 4);
        const int16_t cids[4] = {-1, 0, 1, 2};
        for (int16_t cid : cids) {
            put_i16be(li, cid);
            put_u32be(li, ch_len);
        }
        put_str(li, "8BIM"); put_str(li, blend);
        put_u8(li, opacity); put_u8(li, 0); put_u8(li, 0); put_u8(li, 0);
        put_u32be(li, static_cast<uint32_t>(extra.size()));
        li.insert(li.end(), extra.begin(), extra.end());
    };

    const auto ex_div = make_extra("</Grp>", div_tag);
    const auto ex_fx = make_extra("Old", fx_tag);
    const auto ex_grp = make_extra("GroupA", open_tag);

    // 4x4 raw channel = 2 (comp) + 16 bytes = 18
    append_rec(0, 0, "norm", 255, ex_div, 2);
    append_rec(4, 4, "mul ", 200, ex_fx, 18);
    append_rec(0, 0, "norm", 255, ex_grp, 2);

    // Channel pixel data for layer 0 (4 empty channels)
    for (int i = 0; i < 4; ++i) put_u16be(li, 0);
    // Channel pixel data for layer 1 (A=255, R=255, G=0, B=128)
    auto put_plane = [&](uint8_t val) {
        put_u16be(li, 0); // raw
        for (int i = 0; i < 16; ++i) put_u8(li, val);
    };
    put_plane(255); put_plane(255); put_plane(0); put_plane(128);
    // Channel pixel data for layer 2 (4 empty channels)
    for (int i = 0; i < 4; ++i) put_u16be(li, 0);

    if (li.size() % 2 != 0) put_u8(li, 0);
    put_u32be(psd, static_cast<uint32_t>(li.size() + 4)); // layer & mask section len
    put_u32be(psd, static_cast<uint32_t>(li.size()));     // layer info len
    psd.insert(psd.end(), li.begin(), li.end());

    // Merged image data (omitted)
    return psd;
}

std::vector<uint8_t> build_test_xcf_v011() {
    std::vector<uint8_t> xcf;
    put_str(xcf, "gimp xcf v011");
    put_u8(xcf, 0);
    put_u32be(xcf, 128); // width
    put_u32be(xcf, 64);  // height
    put_u32be(xcf, 0);   // RGB
    put_u32be(xcf, 100); // precision
    // PROP_END
    put_u32be(xcf, 0);
    put_u32be(xcf, 0);
    // Layer pointer table (64-bit): 1 layer followed by 0
    const uint64_t layer_off = static_cast<uint64_t>(xcf.size() + 16);
    put_u64be(xcf, layer_off);
    put_u64be(xcf, 0);
    // Layer header: w=128, h=64, type=1, name_len=5, "Base\0"
    put_u32be(xcf, 128);
    put_u32be(xcf, 64);
    put_u32be(xcf, 1);
    put_u32be(xcf, 5);
    put_str(xcf, "Base");
    put_u8(xcf, 0);
    return xcf;
}

} // namespace

int main() {
    // 1. PSD subset import + CompatibilityReport
    {
        const auto psd_bytes = build_test_psd();
        auto res = formats::import_psd_bytes(psd_bytes, "Fixture");
        OMEGA_CHECK(res.ok());
        const auto& doc = res.value().document;
        const auto& rep = res.value().report;
        OMEGA_CHECK(doc.pixel_dimensions.width == 4 && doc.pixel_dimensions.height == 4);
        OMEGA_CHECK(doc.dpi_x == 300.0 && doc.dpi_y == 300.0);
        OMEGA_CHECK(doc.root_layer_ids.size() == 1);
        const auto* grp = doc.find_layer(doc.root_layer_ids[0]);
        OMEGA_CHECK(grp != nullptr && grp->common.kind == doc::LayerKind::Group);
        OMEGA_CHECK(grp->common.name == "GroupA");
        OMEGA_CHECK(grp->group.child_ids.size() == 1);
        const auto* child = doc.find_layer(grp->group.child_ids[0]);
        OMEGA_CHECK(child != nullptr && child->common.name == "Hi"); // UTF-16BE luni override
        OMEGA_CHECK(child->common.blend_mode == doc::BlendMode::Multiply);
        const doc::Rgba8 p = child->raster.tiles.get_pixel(1, 1);
        OMEGA_CHECK(p.r == 255 && p.g == 0 && p.b == 128 && p.a == 255);
        OMEGA_CHECK(rep.has_code("PSD_TEXT_RASTERIZED"));
        OMEGA_CHECK(rep.has_code("PSD_EFFECTS_UNSUPPORTED"));
        OMEGA_CHECK(rep.has_code("PSD_ICC_PROFILE_DETECTED"));
        OMEGA_CHECK(rep.warning_count() >= 2);

        // Corrupt PSD rejected cleanly
        const std::vector<uint8_t> bad{'N', 'O', 'P', 'E'};
        OMEGA_CHECK(!formats::import_psd_bytes(bad).ok());
    }

    // 2. OpenRaster (.ora) export + import round-trip + Zip-Slip rejection
    {
        doc::Document d;
        d.pixel_dimensions = PixelSize{64, 48};
        d.dpi_x = 150.0;
        d.dpi_y = 150.0;

        doc::Layer l1;
        l1.common.name = "Bottom";
        l1.common.kind = doc::LayerKind::Raster;
        l1.raster.tiles.fill_rect(4, 4, 20, 20, doc::Rgba8{20, 120, 240, 255});
        const Uuid id1 = l1.common.id;

        doc::Layer l2;
        l2.common.name = "Top";
        l2.common.kind = doc::LayerKind::Raster;
        l2.common.blend_mode = doc::BlendMode::Multiply;
        l2.common.opacity = 0.75f;
        l2.raster.tiles.fill_rect(10, 10, 20, 20, doc::Rgba8{220, 40, 40, 255});
        const Uuid id2 = l2.common.id;

        doc::Layer grp;
        grp.common.name = "Artwork";
        grp.common.kind = doc::LayerKind::Group;
        grp.group.child_ids = {id1, id2};
        const Uuid gid = grp.common.id;

        d.root_layer_ids = {gid};
        d.layers.emplace(id1, std::move(l1));
        d.layers.emplace(id2, std::move(l2));
        d.layers.emplace(gid, std::move(grp));

        const auto ora_path = std::filesystem::temp_directory_path() / "omega_p4_test.ora";
        formats::ExportOptions opts;
        opts.format = formats::ExportFormat::Ora;
        OMEGA_CHECK(formats::export_document(d, ora_path, opts).ok());

        auto imp = formats::import_ora(ora_path);
        OMEGA_CHECK(imp.ok());
        const auto& idoc = imp.value().document;
        OMEGA_CHECK(idoc.pixel_dimensions.width == 64 && idoc.pixel_dimensions.height == 48);
        OMEGA_CHECK(idoc.root_layer_ids.size() == 1);
        const auto* ig = idoc.find_layer(idoc.root_layer_ids[0]);
        OMEGA_CHECK(ig != nullptr && ig->common.kind == doc::LayerKind::Group);
        OMEGA_CHECK(ig->group.child_ids.size() == 2);
        const auto* ib = idoc.find_layer(ig->group.child_ids[0]);
        const auto* it = idoc.find_layer(ig->group.child_ids[1]);
        OMEGA_CHECK(ib != nullptr && ib->common.name == "Bottom");
        OMEGA_CHECK(it != nullptr && it->common.name == "Top");
        OMEGA_CHECK(it->common.blend_mode == doc::BlendMode::Multiply);
        OMEGA_CHECK(ib->raster.tiles.get_pixel(8, 8).b == 240);
        OMEGA_CHECK(it->raster.tiles.get_pixel(14, 14).r == 220);
        std::filesystem::remove(ora_path);

        // Zip-Slip .ora rejected by both build_zip_bytes and import_ora
        const auto evil_path = std::filesystem::temp_directory_path() / "omega_p4_evil.ora";
        std::map<std::string, std::vector<uint8_t>> evil_entries;
        const std::string mime = "image/openraster";
        evil_entries["mimetype"] = std::vector<uint8_t>(mime.begin(), mime.end());
        evil_entries["../evil.txt"] = {'X'};
        OMEGA_CHECK(!formats::build_zip_bytes(evil_entries).ok());

        // Construct valid ZIP containing same-length placeholder, then patch filename to ../evil.txt
        std::map<std::string, std::vector<uint8_t>> raw_entries;
        raw_entries["mimetype"] = std::vector<uint8_t>(mime.begin(), mime.end());
        raw_entries["safe_00.txt"] = {'X'}; // 11 bytes == strlen("../evil.txt")
        auto patched_zip = formats::build_zip_bytes(raw_entries);
        OMEGA_CHECK(patched_zip.ok());
        std::string needle = "safe_00.txt";
        std::string evil_name = "../evil.txt";
        auto& zb = patched_zip.value();
        for (std::size_t i = 0; i + needle.size() <= zb.size(); ++i) {
            if (std::equal(needle.begin(), needle.end(), zb.begin() + static_cast<std::ptrdiff_t>(i))) {
                std::copy(evil_name.begin(), evil_name.end(), zb.begin() + static_cast<std::ptrdiff_t>(i));
            }
        }
        OMEGA_CHECK(formats::atomic_write_file(evil_path, zb).ok());
        OMEGA_CHECK(!formats::import_ora(evil_path).ok());
        std::filesystem::remove(evil_path);
    }

    // 3. XCF header/layer-directory import via GeglGimpAdapter
    {
        const auto xcf_path = std::filesystem::temp_directory_path() / "omega_p4_test.xcf";
        const auto xcf_bytes = build_test_xcf_v011();
        {
            std::ofstream out(xcf_path, std::ios::binary | std::ios::trunc);
            out.write(reinterpret_cast<const char*>(xcf_bytes.data()),
                      static_cast<std::streamsize>(xcf_bytes.size()));
        }
        auto xr = workers::GeglGimpAdapter::import_xcf(xcf_path);
        OMEGA_CHECK(xr.ok());
        OMEGA_CHECK(xr.value().document.pixel_dimensions.width == 128);
        OMEGA_CHECK(xr.value().document.pixel_dimensions.height == 64);
        OMEGA_CHECK(xr.value().document.root_layer_ids.size() == 1);
        OMEGA_CHECK(xr.value().document.find_layer(xr.value().document.root_layer_ids[0])->common.name == "Base");
        OMEGA_CHECK(xr.value().report.has_code("XCF_GIMP_CLI_UNAVAILABLE") ||
                    xr.value().report.has_code("XCF_GIMP_CLI_AVAILABLE"));
        std::filesystem::remove(xcf_path);

        // Invalid XCF magic rejected
        const auto bad_xcf = std::filesystem::temp_directory_path() / "omega_p4_bad.xcf";
        {
            std::ofstream out(bad_xcf, std::ios::binary | std::ios::trunc);
            const std::string garbage = "not a real gimp xcf file at all 1234567890";
            out.write(garbage.data(), static_cast<std::streamsize>(garbage.size()));
        }
        OMEGA_CHECK(!workers::GeglGimpAdapter::import_xcf(bad_xcf).ok());
        std::filesystem::remove(bad_xcf);
    }

    // 4. PSD PackBits RLE (compression=1) + unsupported blend mode warning
    {
        std::vector<uint8_t> rle_psd;
        put_str(rle_psd, "8BPS");
        put_u16be(rle_psd, 1);
        for (int i = 0; i < 6; ++i) put_u8(rle_psd, 0);
        put_u16be(rle_psd, 4); // RGBA
        put_u32be(rle_psd, 2); // height
        put_u32be(rle_psd, 4); // width
        put_u16be(rle_psd, 8);
        put_u16be(rle_psd, 3); // RGB
        put_u32be(rle_psd, 0); // color mode data
        put_u32be(rle_psd, 0); // image resources

        // Single layer with PackBits RLE rows (4 identical bytes per row -> header -3, value)
        // Per channel: 2 (comp=1) + 2*2 (row counts) + 2*2 (encoded rows) = 10 bytes
        std::vector<uint8_t> li;
        put_i16be(li, 1);
        put_u32be(li, 0); put_u32be(li, 0);
        put_u32be(li, 2); put_u32be(li, 4);
        put_u16be(li, 4);
        const int16_t cids[4] = {-1, 0, 1, 2};
        for (int16_t cid : cids) { put_i16be(li, cid); put_u32be(li, 10); }
        put_str(li, "8BIM"); put_str(li, "colr"); // unsupported blend mode -> warning
        put_u8(li, 255); put_u8(li, 0); put_u8(li, 0); put_u8(li, 0);
        std::vector<uint8_t> ex;
        put_u32be(ex, 0); put_u32be(ex, 0);
        put_u8(ex, 3); put_str(ex, "RLE"); // total 4 -> already 4-byte aligned
        put_u32be(li, static_cast<uint32_t>(ex.size()));
        li.insert(li.end(), ex.begin(), ex.end());

        auto put_rle_plane = [&](uint8_t val) {
            put_u16be(li, 1); // PackBits RLE
            put_u16be(li, 2); // row 0 byte count
            put_u16be(li, 2); // row 1 byte count
            put_u8(li, static_cast<uint8_t>(static_cast<int8_t>(-3))); put_u8(li, val);
            put_u8(li, static_cast<uint8_t>(static_cast<int8_t>(-3))); put_u8(li, val);
        };
        put_rle_plane(255); put_rle_plane(10); put_rle_plane(200); put_rle_plane(50);
        put_u32be(rle_psd, static_cast<uint32_t>(li.size() + 4));
        put_u32be(rle_psd, static_cast<uint32_t>(li.size()));
        rle_psd.insert(rle_psd.end(), li.begin(), li.end());

        auto res = formats::import_psd_bytes(rle_psd, "RleFixture");
        OMEGA_CHECK(res.ok());
        OMEGA_CHECK(res.value().report.has_code("PSD_UNSUPPORTED_BLEND_MODE"));
        OMEGA_CHECK(res.value().document.root_layer_ids.size() == 1);
        const auto* rl = res.value().document.find_layer(res.value().document.root_layer_ids[0]);
        OMEGA_CHECK(rl != nullptr && rl->common.blend_mode == doc::BlendMode::Normal);
        const doc::Rgba8 p = rl->raster.tiles.get_pixel(3, 1);
        OMEGA_CHECK(p.r == 10 && p.g == 200 && p.b == 50 && p.a == 255);
    }

    return omega_test::finish("integration.phase4_formats");
}
