// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include "omega/document/document.hpp"
#include <QPixmap>

namespace omega::ui {
doc::Document studio_art(int index);
QPixmap artwork_preview(const doc::Document& doc, int width);
}
