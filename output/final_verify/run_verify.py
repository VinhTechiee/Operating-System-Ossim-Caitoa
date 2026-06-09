import difflib
import subprocess
from pathlib import Path

CONFIGS = [
    ("os_0_mlq_paging", "memory"),
    ("os_1_mlq_paging", "memory"),
    ("os_1_singleCPU_mlq_paging", "memory"),
    ("sched", "sched"),
    ("sched_0", "sched"),
    ("sched_1", "sched"),
]

BASE_DIR = Path(__file__).resolve().parents[2]
VERIFY_DIR = BASE_DIR / "output" / "final_verify"
ACTUAL_DIR = VERIFY_DIR / "actual"
DIFF_DIR = VERIFY_DIR / "diff"
RESULT_MEM_DIR = VERIFY_DIR / "result_memory"
RESULT_SCHED_DIR = VERIFY_DIR / "result_sched"

ACTUAL_DIR.mkdir(parents=True, exist_ok=True)
DIFF_DIR.mkdir(parents=True, exist_ok=True)

summary_lines = []

print("Running verification suite...")
for name, ctype in CONFIGS:
    print(f"Running {name}...", end="", flush=True)
    try:
        res = subprocess.run(
            [str(BASE_DIR / "os"), name],
            cwd=BASE_DIR,
            stdout=subprocess.PIPE,
            stderr=subprocess.PIPE,
            text=True,
            timeout=15,
            check=False,
        )
        actual_output = res.stdout
        status = "DONE"
    except subprocess.TimeoutExpired:
        actual_output = "TIMEOUT"
        status = "TIMEOUT"

    actual_path = ACTUAL_DIR / f"{name}.log"
    actual_path.write_text(actual_output)

    if status == "TIMEOUT":
        print(" TIMEOUT")
        summary_lines.append(f"{name}: TIMEOUT")
        (DIFF_DIR / f"{name}_timeout_evidence.txt").write_text(
            "Execution timed out after 15 seconds.\n"
        )
        continue

    expected_dir = RESULT_MEM_DIR if ctype == "memory" else RESULT_SCHED_DIR
    expected_path = expected_dir / f"{name}.text"

    if not expected_path.exists():
        print(" NO EXPECTED FILE FOUND")
        summary_lines.append(f"{name}: NO EXPECTED FILE")
        continue

    expected_output = expected_path.read_text()

    actual_lines = [line.rstrip() for line in actual_output.splitlines() if line.strip()]
    expected_lines = [line.rstrip() for line in expected_output.splitlines() if line.strip()]

    diff = list(difflib.unified_diff(
        expected_lines,
        actual_lines,
        fromfile=f"result_{ctype}/{name}.text",
        tofile=f"actual/{name}.log",
        lineterm="",
    ))

    diff_path = DIFF_DIR / f"{name}.diff"
    if not diff:
        print(" PASS")
        summary_lines.append(f"{name}: PASS")
        if diff_path.exists():
            diff_path.unlink()
    else:
        print(" FAIL (DIFF FOUND)")
        summary_lines.append(f"{name}: OUTPUT DIFF")
        diff_path.write_text("\n".join(diff) + "\n")

summary_path = VERIFY_DIR / "final_summary.txt"
summary_path.write_text("\n".join(summary_lines) + "\n")

print("\nVerification completed. Summary written to output/final_verify/final_summary.txt.")
