// SPDX-License-Identifier: GPL-3.0-or-later
#include "omega/prepress/pdf_writer.hpp"
#include "press_profile.hpp"

#include <expat.h>
#include <qpdf/QPDF.hh>
#include <qpdf/QPDFObjectHandle.hh>
#include <stdexcept>

namespace omega::prepress {
namespace {

void require(bool condition, const char* reason) {
    if (!condition) throw std::runtime_error(reason);
}

struct Operations final : QPDFObjectHandle::ParserCallbacks {
    bool vectors = false;
    bool cmyk = true;
    void handleObject(QPDFObjectHandle token) override {
        if (!token.isOperator()) return;
        const auto op = token.getOperatorValue();
        if (op == "l" || op == "c" || op == "re") vectors = true;
        if (op == "rg" || op == "RG" || op == "cs" || op == "CS" || op == "gs") cmyk = false;
    }
    void handleEOF() override {}
};

struct Xmp {
    bool reading = false;
    int versions = 0;
    std::string value;
    static void XMLCALL start(void* user, const char* name, const char**) {
        auto& x = *static_cast<Xmp*>(user);
        x.reading = std::string_view(name) == "http://www.npes.org/pdfx/ns/id/|GTS_PDFXVersion";
        if (x.reading) ++x.versions;
    }
    static void XMLCALL end(void* user, const char*) {
        static_cast<Xmp*>(user)->reading = false;
    }
    static void XMLCALL text(void* user, const char* s, int n) {
        auto& x = *static_cast<Xmp*>(user);
        if (x.reading && x.value.size() < 64) x.value.append(s, static_cast<size_t>(n));
    }
};

std::string metadata_version(QPDFObjectHandle metadata) {
    require(metadata.isStream() && metadata.getDict().getKey("/Subtype").isNameAndEquals("/XML"),
            "Missing XMP stream");
    const auto data = metadata.getStreamData();
    require(data->getSize() <= 1024 * 1024, "Oversized XMP");
    Xmp x;
    std::unique_ptr<XML_ParserStruct, decltype(&XML_ParserFree)> parser(
        XML_ParserCreateNS(nullptr, '|'), XML_ParserFree);
    require(bool(parser), "Cannot initialize XMP reader");
    XML_SetUserData(parser.get(), &x);
    XML_SetElementHandler(parser.get(), Xmp::start, Xmp::end);
    XML_SetCharacterDataHandler(parser.get(), Xmp::text);
    require(XML_Parse(parser.get(), reinterpret_cast<const char*>(data->getBuffer()),
                      static_cast<int>(data->getSize()), XML_TRUE) == XML_STATUS_OK &&
            x.versions == 1, "Invalid PDF/X metadata");
    return x.value;
}

bool encloses(QPDFObjectHandle outer, QPDFObjectHandle inner) {
    auto a = outer.getArrayAsRectangle();
    auto b = inner.getArrayAsRectangle();
    return a.llx <= b.llx && a.lly <= b.lly && a.urx >= b.urx && a.ury >= b.ury &&
           b.urx > b.llx && b.ury > b.lly;
}

} // namespace

PdfValidationReport PdfXWriter::validate_pdf_bytes(std::span<const uint8_t> bytes) {
    PdfValidationReport report;
    try {
        require(bytes.size() >= 16, "Truncated PDF");
        const std::string_view raw(reinterpret_cast<const char*>(bytes.data()), bytes.size());
        report.has_pdf_header = raw.starts_with("%PDF-");
        require(report.has_pdf_header && raw.substr(0, raw.find_last_not_of(" \t\r\n") + 1).ends_with("%%EOF"),
                "Invalid PDF header or EOF");
        QPDF pdf;
        pdf.setAttemptRecovery(false);
        pdf.setSuppressWarnings(true);
        pdf.processMemoryFile("Omega proof", raw.data(), raw.size());
        report.has_xref_and_eof = true;
        for (auto obj : pdf.getAllObjects()) {
            require(!obj.isNull(), "Invalid indirect object");
            ++report.object_count;
        }
        report.xref_offsets_valid = !pdf.anyWarnings();
        require(report.xref_offsets_valid && !pdf.isEncrypted(), "Damaged or encrypted PDF");
        auto root = pdf.getRoot();
        const auto version = metadata_version(root.getKey("/Metadata"));
        auto info = pdf.getTrailer().getKey("/Info");
        const auto declared = info.getKey("/GTS_PDFXVersion").getStringValue();
        if (version == "PDF/X-1a:2001") {
            require(declared == "PDF/X-1:2001" &&
                    info.getKey("/GTS_PDFXConformance").getStringValue() == version,
                    "Invalid PDF/X-1a conformance metadata");
        } else {
            require(declared == version, "XMP and document version disagree");
        }
        report.has_pdfx1a = version == "PDF/X-1a:2001" && pdf.getPDFVersion() == "1.3";
        report.has_xmp_pdfx4 = version == "PDF/X-4" && pdf.getPDFVersion() == "1.6";
        require(report.has_pdfx1a || report.has_xmp_pdfx4, "Unsupported PDF/X version");

        auto intents = root.getKey("/OutputIntents");
        require(intents.isArray() && intents.getArrayNItems() == 1, "Expected one output intent");
        auto intent = intents.getArrayItem(0);
        auto icc = intent.getKey("/DestOutputProfile");
        require(intent.getKey("/S").isNameAndEquals("/GTS_PDFX") &&
                intent.getKey("/Type").isNameAndEquals("/OutputIntent") &&
                intent.getKey("/OutputConditionIdentifier").isString() &&
                icc.isStream() && icc.getDict().getKey("/N").getIntValue() == 4,
                "Invalid output intent or colour channels");
        auto data = icc.getStreamData();
        detail::PressProfile profile;
        report.has_output_intent = profile.open({data->getBuffer(), data->getSize()});
        require(report.has_output_intent, "Missing or unusable embedded CMYK printer profile");

        const auto& pages = pdf.getAllPages();
        require(pages.size() == 1, "Expected a single proof page");
        auto page = pages.front();
        auto media = page.getKey("/MediaBox");
        auto bleed = page.getKey("/BleedBox");
        auto trim = page.getKey("/TrimBox");
        report.has_media_box = media.isRectangle();
        report.has_bleed_box = bleed.isRectangle();
        report.has_trim_box = trim.isRectangle();
        require(report.has_media_box && report.has_bleed_box && report.has_trim_box &&
                encloses(media, bleed) && encloses(bleed, trim), "Invalid or inconsistent page boxes");

        Operations ops;
        require(page.getKey("/Contents").isStream(), "Missing page content");
        page.parsePageContents(&ops);
        auto resources = page.getKey("/Resources");
        auto images = resources.getKey("/XObject");
        if (!images.isNull()) {
            for (auto [name, image] : images.getDictAsMap()) {
                require(image.isStream(), "Invalid image resource");
                auto dict = image.getDict();
                require(dict.getKey("/Subtype").isNameAndEquals("/Image") &&
                        dict.getKey("/ColorSpace").isNameAndEquals("/DeviceCMYK"),
                        "Unexpected non-CMYK image resource");
                if (dict.hasKey("/SMask")) ops.cmyk = false;
            }
        }
        report.has_cmyk_only = ops.cmyk;
        require(!report.has_pdfx1a || ops.cmyk, "PDF/X-1a contains transparency or non-CMYK operators");
        report.has_preserved_vectors = ops.vectors;
        report.has_fonts_or_outlines = resources.hasKey("/Font") || ops.vectors;
        require(!pdf.anyWarnings(), "PDF parser reported structural warnings");
        report.valid = true;
    } catch (const std::exception& e) {
        report.errors.emplace_back(e.what());
    }
    return report;
}
} // namespace omega::prepress
