// SPDX-License-Identifier: GPL-3.0-or-later
#pragma once

#include <QIcon>
#include <QString>

namespace omega::ui {

// Generates crisp HiDPI programmatic vector icons for Studio tools and personas.
QIcon make_tool_icon(const QString& key);

} // namespace omega::ui
