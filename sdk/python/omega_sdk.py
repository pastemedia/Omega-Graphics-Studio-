#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
"""Python ctypes bindings for the Omega Graphics Studio C99 SDK (omega_sdk_c)."""

from __future__ import annotations

import ctypes
import json
import os
import pathlib
import tempfile


class _DocCreateInfo(ctypes.Structure):
    _fields_ = [
        ("struct_size", ctypes.c_uint32),
        ("title", ctypes.c_char_p),
        ("width_px", ctypes.c_int64),
        ("height_px", ctypes.c_int64),
        ("dpi_x", ctypes.c_double),
        ("dpi_y", ctypes.c_double),
    ]


def _load_library(lib_path: str | None = None) -> ctypes.CDLL:
    candidates = []
    if lib_path:
        candidates.append(lib_path)
    if env := os.environ.get("OMEGA_SDK_LIB"):
        candidates.append(env)
    root = pathlib.Path(__file__).resolve().parents[2]
    candidates.extend(
        [
            str(root / "build/linux-debug/libomega_sdk_c.so"),
            str(root / "build/linux-release/libomega_sdk_c.so"),
            str(root / "build/win-msvc-x64/bin/omega_sdk_c.dll"),
            str(root / "build/win-msvc-x64/Release/omega_sdk_c.dll"),
        ]
    )
    for c in candidates:
        if pathlib.Path(c).exists():
            if hasattr(os, "add_dll_directory"):
                os.add_dll_directory(str(pathlib.Path(c).resolve().parent))
            lib = ctypes.CDLL(c)
            lib.omega_c_api_version.restype = ctypes.c_uint32
            lib.omega_c_last_error.restype = ctypes.c_char_p
            lib.omega_doc_create.argtypes = [ctypes.POINTER(_DocCreateInfo), ctypes.POINTER(ctypes.c_void_p)]
            lib.omega_doc_create.restype = ctypes.c_int
            lib.omega_doc_open_ogd.argtypes = [ctypes.c_char_p, ctypes.POINTER(ctypes.c_void_p)]
            lib.omega_doc_open_ogd.restype = ctypes.c_int
            lib.omega_doc_save_ogd.argtypes = [ctypes.c_void_p, ctypes.c_char_p]
            lib.omega_doc_save_ogd.restype = ctypes.c_int
            lib.omega_doc_destroy.argtypes = [ctypes.c_void_p]
            lib.omega_doc_layer_count.argtypes = [ctypes.c_void_p]
            lib.omega_doc_layer_count.restype = ctypes.c_size_t
            lib.omega_doc_add_fill_layer.argtypes = [
                ctypes.c_void_p, ctypes.c_char_p, ctypes.c_float, ctypes.c_float, ctypes.c_float, ctypes.c_float
            ]
            lib.omega_doc_add_fill_layer.restype = ctypes.c_int
            lib.omega_doc_add_raster_rect.argtypes = [
                ctypes.c_void_p, ctypes.c_char_p, ctypes.c_int32, ctypes.c_int32, ctypes.c_int32,
                ctypes.c_int32, ctypes.c_uint8, ctypes.c_uint8, ctypes.c_uint8, ctypes.c_uint8
            ]
            lib.omega_doc_add_raster_rect.restype = ctypes.c_int
            lib.omega_doc_export.argtypes = [ctypes.c_void_p, ctypes.c_char_p, ctypes.c_char_p]
            lib.omega_doc_export.restype = ctypes.c_int
            lib.omega_doc_export_profiled.argtypes = [*lib.omega_doc_export.argtypes, ctypes.c_char_p]
            lib.omega_doc_export_profiled.restype = ctypes.c_int
            lib.omega_doc_preflight_json.argtypes = [
                ctypes.c_void_p, ctypes.c_char_p, ctypes.c_size_t, ctypes.POINTER(ctypes.c_size_t)
            ]
            lib.omega_doc_preflight_json.restype = ctypes.c_int
            return lib
    raise FileNotFoundError("Could not locate omega_sdk_c shared library. Set OMEGA_SDK_LIB.")


class OmegaDocument:
    """Context-managed wrapper around an opaque omega_doc_t handle."""

    def __init__(self, lib: ctypes.CDLL, handle: ctypes.c_void_p):
        self._lib = lib
        self._handle = handle

    @classmethod
    def create(cls, title: str, width_px: int, height_px: int, dpi: float = 300.0,
               lib_path: str | None = None) -> "OmegaDocument":
        lib = _load_library(lib_path)
        info = _DocCreateInfo(ctypes.sizeof(_DocCreateInfo), title.encode("utf-8"),
                              width_px, height_px, dpi, dpi)
        handle = ctypes.c_void_p()
        rc = lib.omega_doc_create(ctypes.byref(info), ctypes.byref(handle))
        if rc != 0:
            raise RuntimeError(lib.omega_c_last_error().decode("utf-8"))
        return cls(lib, handle)

    def __enter__(self) -> "OmegaDocument":
        return self

    def __exit__(self, *args) -> None:
        self.close()

    def close(self) -> None:
        if self._handle:
            self._lib.omega_doc_destroy(self._handle)
            self._handle = ctypes.c_void_p()

    @property
    def layer_count(self) -> int:
        return int(self._lib.omega_doc_layer_count(self._handle))

    def add_fill_layer(self, name: str, r: float, g: float, b: float, a: float = 1.0) -> None:
        if self._lib.omega_doc_add_fill_layer(self._handle, name.encode("utf-8"), r, g, b, a) != 0:
            raise RuntimeError(self._lib.omega_c_last_error().decode("utf-8"))

    def add_raster_rect(self, name: str, x: int, y: int, w: int, h: int,
                        r: int, g: int, b: int, a: int = 255) -> None:
        rc = self._lib.omega_doc_add_raster_rect(
            self._handle, name.encode("utf-8"), x, y, w, h, r, g, b, a
        )
        if rc != 0:
            raise RuntimeError(self._lib.omega_c_last_error().decode("utf-8"))

    def save_ogd(self, path: str) -> None:
        if self._lib.omega_doc_save_ogd(self._handle, path.encode("utf-8")) != 0:
            raise RuntimeError(self._lib.omega_c_last_error().decode("utf-8"))

    def export(self, fmt: str, path: str, profile: str = "") -> None:
        if self._lib.omega_doc_export_profiled(
            self._handle, fmt.encode(), path.encode(), profile.encode()
        ) != 0:
            raise RuntimeError(self._lib.omega_c_last_error().decode("utf-8"))

    def preflight(self) -> dict:
        needed = ctypes.c_size_t(0)
        self._lib.omega_doc_preflight_json(self._handle, None, 0, ctypes.byref(needed))
        buf = ctypes.create_string_buffer(needed.value + 1)
        rc = self._lib.omega_doc_preflight_json(self._handle, buf, len(buf), ctypes.byref(needed))
        if rc != 0:
            raise RuntimeError(self._lib.omega_c_last_error().decode("utf-8"))
        return json.loads(buf.value.decode("utf-8"))


if __name__ == "__main__":
    lib = _load_library()
    assert lib.omega_c_api_version() == 1
    with tempfile.TemporaryDirectory() as td:
        with OmegaDocument.create("PyDemo", 128, 96, 300.0) as doc:
            doc.add_fill_layer("BG", 1.0, 1.0, 1.0, 1.0)
            doc.add_raster_rect("Box", 10, 10, 40, 40, 30, 140, 230, 255)
            assert doc.layer_count == 2
            ogd = os.path.join(td, "py_demo.ogd")
            pdf = os.path.join(td, "py_demo.pdf")
            doc.save_ogd(ogd)
            profile = os.environ.get("OMEGA_TEST_PROFILE")
            if profile:
                doc.export("pdfx1a", pdf, profile)
                assert pathlib.Path(pdf).read_bytes().startswith(b"%PDF-1.3")
            else:
                try:
                    doc.export("pdfx1a", pdf)
                except RuntimeError as error:
                    assert "CMYK" in str(error)
                else:
                    raise AssertionError("Missing profile was accepted")
            assert os.path.getsize(ogd) > 100
            pf = doc.preflight()
            assert "findings" in pf
    print("Python SDK self-test OK (API v1, OGD + PDF profile handling + preflight verified)")
