import os
from harness.device_harness import ArduinoDUT

port = os.environ["ARDUINO_PORT"]
dut = ArduinoDUT(port)

print(dut.cmd("PING"))
print(dut.cmd("INFO"))
print(dut.cmd("READ"))

dut.close()
