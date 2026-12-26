// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include <QPixmap>

namespace omega::ui {
doc::Document catalogue_art(int index, int palette, int variant);
doc::Document folio_master();
doc::Document studio_art(int index);
QPixmap artwork_preview(const doc::Document& doc, int width);
}
