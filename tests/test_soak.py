import json
import os
import time
import pytest

@pytest.mark.slow
def test_soak_80s(dut):
    ms = 80000
    d = dut.cmd_json(f"SOAK {ms}", overall_timeout=(ms / 1000) + 20)

    os.makedirs("artifacts", exist_ok=True)
    with open(f"artifacts/soak_{int(time.time())}.json", "w", encoding="utf-8") as f:
        json.dump(d, f, ensure_ascii=False, indent=2)

    # если прошивка вдруг подрезала ms, увидим это тут
    assert d["ms"] == ms
    assert d["loops"] > 200
    assert 0 <= d["raw_min"] <= d["raw_max"] <= 1023
    assert d["ms"] == min(ms, 120000)
