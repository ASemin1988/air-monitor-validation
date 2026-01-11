import os
import pytest
from harness.device_harness import ArduinoDUT

@pytest.fixture(scope="session")
def dut():
    port = os.environ.get("ARDUINO_PORT")
    if not port:
        pytest.skip("Set ARDUINO_PORT=COMx")
    d = ArduinoDUT(port)
    yield d
    d.close()
