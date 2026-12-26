// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/ai/model_manager.hpp"
#include "omega/document/document.hpp"
#include "omega/foundation/hash.hpp"
#include "omega/plugins/plugin_host.hpp"
#include "omega/sdk/omega_sdk.hpp"

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace {

void write_bytes(const std::filesystem::path& p, const std::string& content) {
    std::filesystem::create_directories(p.parent_path());
    std::ofstream out(p, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

} // namespace

int main() {
    using namespace omega;

    const auto tmp = std::filesystem::temp_directory_path() / "omega_p6_integration";
    std::filesystem::remove_all(tmp);
    std::filesystem::create_directories(tmp);

    // 1. C99 ABI & C++20 RAII SDK wrapper
    {
        OMEGA_CHECK(omega_c_api_version() == OMEGA_C_API_VERSION);
        OMEGA_CHECK(omega_c_api_version() == 1u);

        auto d = sdk::Document::create("SdkDoc", 640, 480, 300.0);
        OMEGA_CHECK(d.has_value() && d->valid());
        OMEGA_CHECK(d->add_fill_layer("Backdrop", 0.1f, 0.2f, 0.3f, 1.0f));
        OMEGA_CHECK(d->add_raster_rect("Accent", 20, 20, 120, 80, 230, 90, 40, 255));
        OMEGA_CHECK(d->layer_count() == 2);

        const auto ogd_path = tmp / "sdk_test.ogd";
        const auto pdfx1a_path = tmp / "sdk_test_x1a.pdf";
        OMEGA_CHECK(d->save_ogd(ogd_path.string()));
        OMEGA_CHECK(d->export_to("pdfx1a", pdfx1a_path.string(), OMEGA_TEST_PROFILE));

        std::ifstream pin(pdfx1a_path, std::ios::binary);
        std::string hdr(8, '\0');
        pin.read(hdr.data(), 8);
        OMEGA_CHECK(hdr == "%PDF-1.3");

        const std::string preflight = d->preflight_json();
        OMEGA_CHECK(preflight.find("findings") != std::string::npos ||
                    preflight.find("{") != std::string::npos);

        auto reopened = sdk::Document::open_ogd(ogd_path.string());
        OMEGA_CHECK(reopened.has_value() && reopened->layer_count() == 2);

        // Invalid struct_size rejected cleanly
        omega_doc_create_info_t bad{};
        bad.struct_size = 4;
        omega_doc_t* bad_doc = nullptr;
        OMEGA_CHECK(omega_doc_create(&bad, &bad_doc) == OMEGA_STATUS_INVALID_ARGUMENT);
        OMEGA_CHECK(bad_doc == nullptr);
        OMEGA_CHECK(omega_c_last_error() != nullptr);
    }

    // 2. Isolated Plugin Host (manifest validation, SHA-256 integrity, capability gating, worker job)
    {
        const auto plugin_dir = tmp / "good_plugin";
        const std::string ep_code = "#!/usr/bin/env python3\nprint('ok')\n";
        const std::string ep_sha = sha256_hex(
            std::vector<uint8_t>(ep_code.begin(), ep_code.end()));
        write_bytes(plugin_dir / "main.py", ep_code);
        write_bytes(plugin_dir / "plugin.json",
                    "{\n"
                    "  \"id\": \"org.omega.sample\",\n"
                    "  \"name\": \"Sample Filter\",\n"
                    "  \"version\": \"1.0.0\",\n"
                    "  \"api_version\": 1,\n"
                    "  \"entrypoint\": \"main.py\",\n"
                    "  \"license\": \"MIT\",\n"
                    "  \"sha256\": \"" + ep_sha + "\",\n"
                    "  \"capabilities\": [\"read_document\", \"run_worker\"]\n"
                    "}\n");

        plugins::PluginHost host;
        OMEGA_CHECK(host.register_plugin(plugin_dir).ok());
        OMEGA_CHECK(host.plugin_count() == 1);
        OMEGA_CHECK(host.check_capability("org.omega.sample",
                                          plugins::PluginCapability::ReadDocument).ok());
        auto denied = host.check_capability("org.omega.sample",
                                            plugins::PluginCapability::ExportRender);
        OMEGA_CHECK(!denied.ok() && denied.error().code == ErrorCode::SecurityViolation);

        doc::Document wdoc;
        wdoc.revision = 7;
        auto job = host.prepare_sandboxed_job("org.omega.sample", wdoc, "apply_filter");
        OMEGA_CHECK(job.ok());
        OMEGA_CHECK(job.value().base_revision == 7);
        OMEGA_CHECK(job.value().preserve_source);
        OMEGA_CHECK(job.value().engine == "plugin:org.omega.sample");

        // Reject bad api_version
        auto bad_api = plugins::PluginHost::parse_manifest(
            "{\"id\":\"x\",\"api_version\":99,\"entrypoint\":\"a.py\"}");
        OMEGA_CHECK(!bad_api.ok());

        // Reject path traversal
        auto bad_path = plugins::PluginHost::parse_manifest(
            "{\"id\":\"x\",\"api_version\":1,\"entrypoint\":\"../evil.py\"}");
        OMEGA_CHECK(!bad_path.ok() && bad_path.error().code == ErrorCode::SecurityViolation);

        // Reject tampered entrypoint SHA-256
        const auto tampered_dir = tmp / "tampered_plugin";
        write_bytes(tampered_dir / "main.py", "tampered");
        write_bytes(tampered_dir / "plugin.json",
                    "{\"id\":\"org.omega.bad\",\"api_version\":1,\"entrypoint\":\"main.py\","
                    "\"sha256\":\"" + ep_sha + "\",\"capabilities\":[\"read_document\"]}");
        auto tamper_res = host.register_plugin(tampered_dir);
        OMEGA_CHECK(!tamper_res.ok() && tamper_res.error().code == ErrorCode::IntegrityError);
    }

    // 3. Optional Offline AI Model Manager
    {
        const auto cat = ai::ModelManager::catalog();
        OMEGA_CHECK(cat.size() == 5);
        for (const auto& m : cat) {
            OMEGA_CHECK(!m.license_spdx.empty());
        }

        const auto& rembg = cat[0];     // rembg-u2net (4096 MB min)
        const auto& upscale = cat[2];   // realesrgan-x4plus (8192 MB min)

        ai::HardwareProfile low_ram{4096, 0, false};
        ai::HardwareProfile high_ram{16384, 4096, false};
        OMEGA_CHECK(ai::ModelManager::check_hardware_gate(rembg, low_ram).ok());
        OMEGA_CHECK(!ai::ModelManager::check_hardware_gate(upscale, low_ram).ok());
        OMEGA_CHECK(ai::ModelManager::check_hardware_gate(upscale, high_ram).ok());

        // Checksum & license consent gates on local install
        const auto fake_model = tmp / "u2net.onnx";
        const std::string model_bytes = "OMEGA_DUMMY_ONNX_MODEL";
        write_bytes(fake_model, model_bytes);
        ai::AiModelSpec signed_spec = rembg;
        signed_spec.expected_sha256 = sha256_hex(
            std::vector<uint8_t>(model_bytes.begin(), model_bytes.end()));

        auto no_consent = ai::ModelManager::install_local_model(
            signed_spec, fake_model, tmp / "models", false);
        OMEGA_CHECK(!no_consent.ok() && no_consent.error().code == ErrorCode::SecurityViolation);

        auto installed = ai::ModelManager::install_local_model(
            signed_spec, fake_model, tmp / "models", true);
        OMEGA_CHECK(installed.ok() && std::filesystem::exists(installed.value()));

        ai::AiModelSpec wrong_sha = rembg;
        wrong_sha.expected_sha256 = "0000000000000000000000000000000000000000000000000000000000000000";
        auto bad_sha = ai::ModelManager::install_local_model(
            wrong_sha, fake_model, tmp / "models_bad", true);
        OMEGA_CHECK(!bad_sha.ok() && bad_sha.error().code == ErrorCode::IntegrityError);

        // Opt-in guard & source-preserving offline fallbacks
        doc::Layer src_layer;
        src_layer.common.name = "Portrait";
        src_layer.common.kind = doc::LayerKind::Raster;
        src_layer.raster.tiles.fill_rect(0, 0, 16, 16, doc::Rgba8{240, 240, 240, 255}); // bg
        src_layer.raster.tiles.fill_rect(4, 4, 8, 8, doc::Rgba8{20, 80, 200, 255});     // fg

        auto denied_ai = ai::ModelManager::run_task(rembg, src_layer, 16, 16, low_ram, false);
        OMEGA_CHECK(!denied_ai.ok() && denied_ai.error().code == ErrorCode::SecurityViolation);

        auto bg_res = ai::ModelManager::run_task(rembg, src_layer, 16, 16, low_ram, true);
        OMEGA_CHECK(bg_res.ok());
        OMEGA_CHECK(bg_res.value().source_preserved);
        OMEGA_CHECK(bg_res.value().output_layer.raster.tiles.get_pixel(0, 0).a == 0);
        OMEGA_CHECK(bg_res.value().output_layer.raster.tiles.get_pixel(8, 8).a == 255);
        // Source untouched
        OMEGA_CHECK(src_layer.raster.tiles.get_pixel(0, 0).a == 255);

        auto up_res = ai::ModelManager::run_task(upscale, src_layer, 16, 16, high_ram, true);
        OMEGA_CHECK(up_res.ok());
        OMEGA_CHECK(up_res.value().source_preserved);
        OMEGA_CHECK(up_res.value().output_layer.raster.tiles.get_pixel(16, 16).b == 200);
        OMEGA_CHECK(up_res.value().output_layer.raster.tiles.get_pixel(20, 20).a == 255);
    }

    std::filesystem::remove_all(tmp);
    return omega_test::finish("integration.phase6_sdk_plugins_ai");
}
