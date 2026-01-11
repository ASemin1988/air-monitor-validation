from time import time


def test_ping(dut):
    r = dut.cmd("PING")
    if not r.ok:
        time.sleep(0.3)
        r = dut.cmd("PING")
    assert r.ok and "PONG" in r.payload

def test_info(dut):
    info = dut.cmd_json("INFO")
    assert info["board"] == "uno"
    assert "fw" in info

def test_read_schema(dut):
    data = dut.cmd_json("READ")
    for k in ("t", "h", "mq_raw", "eco2", "status"):
        assert k in data
