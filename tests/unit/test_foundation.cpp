// SPDX-License-Identifier: GPL-3.0-or-later
#include "test_framework.hpp"

#include "omega/foundation/geometry.hpp"
#include "omega/foundation/hash.hpp"
#include "omega/foundation/json.hpp"
#include "omega/foundation/uuid.hpp"

#include <numbers>

int main() {
    using namespace omega;

    // UUID round trip
    const Uuid id = generate_uuid_v4();
    const std::string id_str = uuid_to_string(id);
    OMEGA_CHECK(id_str.size() == 36);
    const auto parsed = uuid_from_string(id_str);
    OMEGA_CHECK(parsed.has_value() && *parsed == id);
    OMEGA_CHECK(!uuid_from_string("not-a-uuid").has_value());

    OMEGA_CHECK(sha256_hex(std::string(1000000, 'a')) ==
                "cdc76e5c9914fb9281a1c7e284d73e67f1809a48a497200e046d39ccc7112cd0");

    // SHA-256 NIST test vectors
    OMEGA_CHECK(sha256_hex("") ==
                "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    OMEGA_CHECK(sha256_hex("abc") ==
                "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");

    // CRC32 standard vector ("123456789" -> 0xCBF43926)
    const std::string digits = "123456789";
    const uint32_t crc = crc32(
        std::span<const uint8_t>(reinterpret_cast<const uint8_t*>(digits.data()), digits.size()));
    OMEGA_CHECK(crc == 0xCBF43926U);

    // Physical unit conversion
    OMEGA_CHECK_NEAR(to_pixels(1.0, PhysicalUnit::Inches, 300.0), 300.0, 1e-9);
    OMEGA_CHECK_NEAR(to_pixels(25.4, PhysicalUnit::Millimeters, 300.0), 300.0, 1e-6);
    OMEGA_CHECK_NEAR(to_pixels(72.0, PhysicalUnit::Points, 300.0), 300.0, 1e-6);

    // Affine Transform2d compose & invert
    const Transform2d t = Transform2d::scale(2.0, 3.0)
                              .compose(Transform2d::rotate(std::numbers::pi / 4.0))
                              .compose(Transform2d::translate(15.0, -25.0));
    const auto inv = t.invert();
    OMEGA_CHECK(inv.has_value());
    const DocumentCoord mapped = t.map_point(10.0, 20.0);
    const DocumentCoord back = inv->map_point(mapped.x, mapped.y);
    OMEGA_CHECK_NEAR(back.x, 10.0, 1e-9);
    OMEGA_CHECK_NEAR(back.y, 20.0, 1e-9);

    // JSON parse/dump round trip (including UTF-8 Meitei Mayek text)
    JsonValue obj = JsonValue::make_object();
    obj["title"] = "Omega";
    obj["rev"] = static_cast<uint64_t>(42);
    obj["ok"] = true;
    obj["meitei"] = "ꯃꯩꯇꯩ ꯃꯌꯦꯛ";
    JsonValue arr = JsonValue::make_array();
    arr.as_array() = {1, 2.5, "x"};
    obj["items"] = std::move(arr);
    const std::string dumped = obj.dump(2);
    const auto json_rt = JsonValue::parse(dumped);
    OMEGA_CHECK(json_rt.ok());
    OMEGA_CHECK(json_rt.value().find("rev")->as_uint64() == 42);
    OMEGA_CHECK(json_rt.value().find("meitei")->as_string() == "ꯃꯩꯇꯩ ꯃꯌꯦꯛ");
    OMEGA_CHECK(json_rt.value().find("items")->as_array().size() == 3);

    return omega_test::finish("unit.foundation");
}
