def test_ranges(dut):
    d = dut.cmd_json("READ")

    assert 0 <= int(d["mq_raw"]) <= 1023
    assert d["status"] in {"BOOT","WARM","OK","WIRE","WARN","ALRM"}

    if d["t"] is not None:
        assert -20 <= float(d["t"]) <= 80
    if d["h"] is not None:
        assert 0 <= float(d["h"]) <= 100

    if d["eco2"] is not None:
        assert float(d["eco2"]) >= 0

def test_read_20_times(dut):
    for _ in range(20):
        d = dut.cmd_json("READ")
        assert "mq_raw" in d
