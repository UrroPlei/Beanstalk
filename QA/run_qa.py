#!/usr/bin/env python3
"""Runner unico da suite de QA automatizado do projeto Beanstalk."""

from __future__ import annotations

import argparse
import platform
import sys
import time
import unittest
from datetime import datetime, timezone
from pathlib import Path
from typing import Dict, List

QA_DIR = Path(__file__).resolve().parent
if str(QA_DIR) not in sys.path:
    sys.path.insert(0, str(QA_DIR))

from qa_utils import detect_layout, get_git_branch  # noqa: E402

TEST_MODULES = [
    ("Sensores, Calibracao & RTC/NTP", "test_sensores"),
    ("Irrigacao, Travas & Comandos", "test_irrigacao"),
    ("Comunicacao MQTT/TLS, WDT & Web", "test_comunicacao_web"),
    ("Seguranca & Infraestrutura Docker", "test_seguranca_infra"),
]


def run_module(module_name: str, verbosity: int) -> unittest.TestResult:
    loader = unittest.TestLoader()
    suite = loader.loadTestsFromName(module_name)
    runner = unittest.TextTestRunner(stream=sys.stdout, verbosity=verbosity)
    return runner.run(suite)


def generate_markdown_report(
    branch: str,
    layout: str,
    results: List[Dict[str, object]],
    total_time: float,
) -> str:
    now_str = datetime.now(timezone.utc).strftime("%Y-%m-%d %H:%M:%S UTC")
    tot_run = sum(int(r["run"]) for r in results)
    tot_pass = sum(int(r["passed"]) for r in results)
    tot_fail = sum(int(r["failures"]) for r in results)
    tot_err = sum(int(r["errors"]) for r in results)
    tot_skip = sum(int(r["skipped"]) for r in results)
    overall = "PASS" if (tot_fail == 0 and tot_err == 0) else "FAIL"

    lines = [
        "# Relatorio de QA Automatizado - Projeto Beanstalk",
        "",
        f"- **Data da execucao:** `{now_str}`",
        f"- **Branch Git:** `{branch}`",
        f"- **Layout detectado:** `{layout}`",
        f"- **Python:** `{platform.python_version()}` ({platform.system()} {platform.release()})",
        f"- **Compilador C++ (`g++` / `arduino-cli`):** nao instalado no ambiente (suite Python zero-dependencias executada)",
        f"- **Resultado Geral:** **{overall}** (`{tot_pass}/{tot_run}` aprovados, `{tot_skip}` pulados, `{tot_fail}` falhas, `{tot_err}` erros em `{total_time:.3f}s`)",
        "",
        "## Resumo por Modulo",
        "",
        "| Modulo | Arquivo | Executados | Aprovados | Pulados | Falhas | Erros | Status |",
        "| :--- | :--- | :---: | :---: | :---: | :---: | :---: | :---: |",
    ]

    for r in results:
        status = "PASS" if (int(r["failures"]) == 0 and int(r["errors"]) == 0) else "FAIL"
        lines.append(
            f"| {r['label']} | `QA/{r['module']}.py` | {r['run']} | {r['passed']} | "
            f"{r['skipped']} | {r['failures']} | {r['errors']} | **{status}** |"
        )

    lines.extend(
        [
            "",
            "## Comando Executado",
            "",
            "```bash",
            "python QA/run_qa.py",
            "```",
            "",
            "## Compatibilidade entre Branches (`dev` vs `main`)",
            "",
            "- Na branch **`dev`** (arquitetura modular `src/` + `config/Configuracao.h`), todos os modulos executam 100% dos testes sem skips.",
            "- Na branch **`main`** (layout legado `pe_de_feijao_ota.ino`), a suite detecta automaticamente o layout legado: testes exclusivos de modulos novos (ex.: `WDT` hardware, `Fallback NTP`, `Console Web Basic Auth`, `toggle TLS`) sao marcados como `SKIP` com justificativa clara, enquanto os testes compartilhados de calibracao, seguranca, `.zip` e infraestrutura Docker/Mosquitto/Telegraf/Grafana sao executados integralmente.",
            "",
        ]
    )
    return "\n".join(lines)


def main() -> int:
    parser = argparse.ArgumentParser(description="Executa a suite completa de QA do Beanstalk.")
    parser.add_argument(
        "-q", "--quiet", action="store_true", help="Saida compacta (verbosity=1)"
    )
    parser.add_argument(
        "--write-report",
        action="store_true",
        help="Atualiza QA/relatorio_qa.md com os resultados desta execucao",
    )
    args = parser.parse_args()

    branch = get_git_branch()
    layout = detect_layout()
    verbosity = 1 if args.quiet else 2

    print("=" * 72)
    print(f"BEANSTALK QA SUITE | Branch: {branch} | Layout: {layout} | Python {platform.python_version()}")
    print("=" * 72)

    t0 = time.perf_counter()
    summary: List[Dict[str, object]] = []

    for label, mod_name in TEST_MODULES:
        print(f"\n>>> [{label}] ({mod_name}.py)")
        res = run_module(mod_name, verbosity=verbosity)
        passed = res.testsRun - len(res.failures) - len(res.errors) - len(res.skipped)
        summary.append(
            {
                "label": label,
                "module": mod_name,
                "run": res.testsRun,
                "passed": passed,
                "skipped": len(res.skipped),
                "failures": len(res.failures),
                "errors": len(res.errors),
            }
        )

    elapsed = time.perf_counter() - t0
    tot_run = sum(int(r["run"]) for r in summary)
    tot_pass = sum(int(r["passed"]) for r in summary)
    tot_skip = sum(int(r["skipped"]) for r in summary)
    tot_fail = sum(int(r["failures"]) for r in summary)
    tot_err = sum(int(r["errors"]) for r in summary)

    print("\n" + "=" * 72)
    print("RESUMO FINAL QA")
    print("-" * 72)
    for r in summary:
        st = "PASS" if (int(r["failures"]) == 0 and int(r["errors"]) == 0) else "FAIL"
        print(
            f"  [{st}] {r['label']:<36} "
            f"run={r['run']:>2} pass={r['passed']:>2} skip={r['skipped']:>2} "
            f"fail={r['failures']:>2} err={r['errors']:>2}"
        )
    print("-" * 72)
    overall = "PASS" if (tot_fail == 0 and tot_err == 0) else "FAIL"
    print(
        f"TOTAL: {overall} | run={tot_run} pass={tot_pass} skip={tot_skip} "
        f"fail={tot_fail} err={tot_err} | tempo={elapsed:.3f}s"
    )
    print("=" * 72)

    if args.write_report:
        report_path = QA_DIR / "relatorio_qa.md"
        report_path.write_text(
            generate_markdown_report(branch, layout, summary, elapsed),
            encoding="utf-8",
        )
        print(f"Relatorio salvo em: {report_path}")

    return 0 if overall == "PASS" else 1


if __name__ == "__main__":
    raise SystemExit(main())
