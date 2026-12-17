# ECE 520 HDMI IMAGE PROCESSING FINAL PROJECT 

# INSTRUCTIONS

# Required Equipment

- Digilent Zybo Z7-10
- Computer with Vivado and Vitis Classic 2023.1
- Two HDMI cables
- HDMI video source
- HDMI monitor
- Micro-USB cable
- Tera Term or another serial terminal

# Download the Project

Clone the GitHub repository:

git clone https://github.com/DanielKhro/HDMI-Image-Processing.git

# Generate Vivado Bitstream
1. Open Vivado 2023.1
2. Open the project:
hw/hw.xpr
3. Open the block design and select Validate Design.
4. Select Generate Bitstream.
5. Wait for synthesis, implementation, and bitstream generation to finish.
6. Select File → Export → Export Hardware.
7. Enable Include Bitstream.
8. Export the hardware as:
   hw/design_1_wrapper.xsa

# Import Project into Vitis
1. Open Vitis Classic 2023.1.
2. Select or create a workspace.
3. Select File → Import.
4. Choose General → Existing Projects into Workspace.
5. Select the repository’s vitis_workspace folder as the root directory.
6. Import these projects without copying them:

   - design_1_wrapper

   - Zybo-Z7-10-HDMI

   - Zybo-Z7-10-HDMI_system
7. Right-click the design_1_wrapper platform project.
8. Select Update Hardware Specification.
9. Select the newly exported:
   hw/design_1_wrapper.xsa
10. Rebuild the platform project.
11. Build the Zybo-Z7-10-HDMI_system project.

# Connect the Hardware
1. Turn off the Zybo Z7-10.
2. Place jumper JP5 over the pins labeled JTAG.
3. Connect the HDMI source to HDMI RX.
4. Connect the monitor to HDMI TX.
5. Connect the computer to the board’s USB-JTAG/UART port.
6. Turn on the board.

# Configure Serial Terminal
Baud rate:    115200

Data bits:    8

Parity:       None

Stop bits:    1

Flow control: None

# Program and Run the Project
1. In Vitis, select Xilinx → Program FPGA.
2. Confirm the correct bitstream is selected.
3. Program the FPGA.
4. Right-click the Zybo-Z7-10-HDMI application.
5. Select Run As → Launch on Hardware.
6. The HDMI demonstration menu should appear in Tera Term.
7. The HDMI output should appear on the connected monitor.

# Switch-Controlled Modes
Set the two lowest switches and then press c in Tera Term.