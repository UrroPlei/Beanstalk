"""Utilitarios compartilhados pela suite de QA automatizado do projeto Beanstalk."""

from __future__ import annotations

import os
import re
import subprocess
import unittest
from pathlib import Path
from typing import Dict, List, Optional

QA_DIR = Path(__file__).resolve().parent
REPO_ROOT = QA_DIR.parent


def detect_layout() -> str:
    """Detecta se o repositorio esta no layout modular (dev) ou legado (main)."""
    if (REPO_ROOT / "src" / "main.ino").is_file() and (
        REPO_ROOT / "config" / "Configuracao.h"
    ).is_file():
        return "modular"
    if (REPO_ROOT / "pe_de_feijao_ota.ino").is_file():
        return "legacy"
    return "unknown"


def is_modular() -> bool:
    return detect_layout() == "modular"


def get_git_branch() -> str:
    """Retorna o nome da branch Git atual, ou 'desconhecida' se indisponivel."""
    try:
        out = subprocess.check_output(
            ["git", "rev-parse", "--abbrev-ref", "HEAD"],
            cwd=str(REPO_ROOT),
            stderr=subprocess.DEVNULL,
            text=True,
            timeout=5,
        )
        return out.strip()
    except Exception:
        return "desconhecida"


def require_modular(test_case: unittest.TestCase, feature: str = "") -> None:
    """Pula graciosamente testes exclusivos da arquitetura modular quando na branch main."""
    if not is_modular():
        detalhe = f" ({feature})" if feature else ""
        test_case.skipTest(
            f"Layout legado detectado (branch '{get_git_branch()}'); "
            f"teste requer arquitetura modular src/ + config/ da branch dev{detalhe}."
        )


def read_text(rel_path: str) -> str:
    """Le um arquivo relativo a raiz do repositorio em UTF-8."""
    path = REPO_ROOT / rel_path
    return path.read_text(encoding="utf-8", errors="replace")


def get_active_firmware_files() -> List[Path]:
    """Retorna os arquivos de firmware ativos conforme o layout detectado."""
    if is_modular():
        files: List[Path] = []
        cfg = REPO_ROOT / "config" / "Configuracao.h"
        if cfg.is_file():
            files.append(cfg)
        src_dir = REPO_ROOT / "src"
        if src_dir.is_dir():
            for p in sorted(src_dir.iterdir()):
                if p.suffix in (".ino", ".cpp", ".h"):
                    files.append(p)
        return files

    legacy_ino = REPO_ROOT / "pe_de_feijao_ota.ino"
    return [legacy_ino] if legacy_ino.is_file() else []


def extract_cpp_scalar(content: str, name: str) -> Optional[str]:
    """Extrai o valor textual de uma constante C++ `static const ... NAME = VALUE;`."""
    pattern = re.compile(
        rf"(?:static\s+)?const\s+[\w\s\*]+?\b{re.escape(name)}\s*=\s*([^;]+);"
    )
    match = pattern.search(content)
    return match.group(1).strip() if match else None


def extract_cpp_float(content: str, name: str) -> float:
    raw = extract_cpp_scalar(content, name)
    if raw is None:
        raise AssertionError(f"Constante C++ '{name}' nao encontrada.")
    cleaned = raw.rstrip("fFulL").strip()
    return float(cleaned)


def extract_cpp_int(content: str, name: str) -> int:
    raw = extract_cpp_scalar(content, name)
    if raw is None:
        raise AssertionError(f"Constante C++ '{name}' nao encontrada.")
    cleaned = re.sub(r"[uUlL]+", "", raw).strip()
    # Suporta expressoes simples como `3 * 60 * 60` ou hex `0x70`
    if re.fullmatch(r"0x[0-9a-fA-F]+", cleaned):
        return int(cleaned, 16)
    if re.fullmatch(r"[0-9\s\*\+\-\/]+", cleaned):
        return int(eval(cleaned, {"__builtins__": {}}, {}))  # noqa: S307
    return int(cleaned)


def extract_cpp_bool(content: str, name: str) -> bool:
    raw = extract_cpp_scalar(content, name)
    if raw is None:
        raise AssertionError(f"Constante C++ '{name}' nao encontrada.")
    val = raw.strip().lower()
    if val == "true":
        return True
    if val == "false":
        return False
    raise AssertionError(f"Valor booleano invalido para '{name}': {raw}")


def extract_cpp_string(content: str, name: str) -> str:
    raw = extract_cpp_scalar(content, name)
    if raw is None:
        raise AssertionError(f"Constante C++ '{name}' nao encontrada.")
    m = re.fullmatch(r'"([^"]*)"', raw.strip())
    if not m:
        raise AssertionError(f"Valor string invalido para '{name}': {raw}")
    return m.group(1)


def extract_cpp_int_array(content: str, name: str) -> List[int]:
    pattern = re.compile(
        rf"(?:static\s+)?const\s+[\w\s]+?\b{re.escape(name)}\s*\[\s*\d*\s*\]\s*=\s*\{{([^}}]+)\}}\s*;"
    )
    match = pattern.search(content)
    if not match:
        raise AssertionError(f"Array C++ '{name}' nao encontrado.")
    items = [item.strip() for item in match.group(1).split(",") if item.strip()]
    return [int(re.sub(r"[uUlL]+", "", item), 0) for item in items]


def extract_cpp_token_array(content: str, name: str) -> List[str]:
    pattern = re.compile(
        rf"(?:static\s+)?const\s+[\w\s]+?\b{re.escape(name)}\s*\[\s*\d*\s*\]\s*=\s*\{{([^}}]+)\}}\s*;"
    )
    match = pattern.search(content)
    if not match:
        raise AssertionError(f"Array C++ '{name}' nao encontrado.")
    return [item.strip() for item in match.group(1).split(",") if item.strip()]
