/** @file cppux.h
 *  Single include for CPPUX clients.
 *  On Windows/macOS/Linux this works with NO desktop manager installed:
 *  the framework selects the native device + native font backend automatically.
 */
#pragma once
#include "cppux/platform.h"
#include "cppux/common.h"
#include "cppux/backend/registry.h"
#include "cppux/backend/device.h"
#include "cppux/text/utf8.h"
#include "cppux/text/font.h"
#include "cppux/text/font_manager.h"
#include "cppux/text/native_font.h"
#include "cppux/text/layout.h"
#include "cppux/render/painter.h"
#include "cppux/canvas.h"
#include "cppux/element.h"
#include "cppux/client.h"
#include "cppux/desktop.h"
