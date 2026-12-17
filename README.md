# Overview
This project implements an HDMI image-processing system using the Digilent Zybo Z7-10 development board. Video is received through the board’s HDMI RX port, transferred through the FPGA and DDR memory, processed by software running on the ARM Cortex-A9 processor, and displayed through HDMI TX. Along with the display, effects are added to simulate different filtes and processes used with pixel manipulation.

# Design Summary
The system uses the Zybo Z7-10 programmable logic to capture HDMI video, convert it into RGB pixel data, and store video frames in DDR memory through AXI VDMA. Software on the Zynq ARM processor accesses these framebuffers to apply grayscale conversion, binary thresholding, and Sobel edge detection. VDMA then reads the processed frame from DDR, converts it into an HDMI-compatible signal, and sends it to the HDMI TX port for display. A dual-channel AXI GPIO peripheral links the board’s switches and LEDs to the processor: the switches select the image-processing mode, and the LEDs show which mode is active. This architecture illustrates hardware/software co-design, combining FPGA-based video transfer and physical I/O with software-based image processing and control.

# Verification and Results
The block design was validated successfully and sysnthesis implementation were run without errors. Once the bitstream was generated and I exported the hardware to Vitis, to test the grayscale, binary threshold, and sobel edge detection procedures. The physical switches correctly selected each processing mode, while the LEDs indicated the active selection. UART communication through Tera Term also operated correctly at 115200 baud.

# Known Issues or Limitations
The effects only impact the next frame, it is not a live filter that overlaps all the frames incoming. A future upgrade would improve this to make it capable of doing it at a certain refresh rate

# Video Demo
https://youtu.be/uUz7rpU4vew?is=GxUw_AfHDMEGOIW3

# References
Digilent, “Zybo Z7 HDMI Demo,” Digilent Reference. https://digilent.com/reference/programmable-logic/zybo-z7/demos/hdmi. 

Digilent, “Zybo Z7 Board Reference Manual.” https://digilent.com/reference/_media/reference/programmable-logic/zybo-z7/zybo-z7_rm.pdf. 

AMD, “AXI Video Direct Memory Access v6.3 LogiCORE IP Product Guide,” PG020. https://docs.amd.com/r/en-US/pg020_axi_vdma.

AMD, “AXI GPIO v2.0 LogiCORE IP Product Guide,” PG144. https://docs.amd.com/r/en-US/pg144-axi-gpio. 

AMD, “AXI4-Stream Video IP and System Design Guide,” UG934. https://docs.amd.com/r/en-US/ug934_axi_videoIP.

Digilent, “Vivado Library,” GitHub. https://github.com/Digilent/vivado-library. 

AMD, “Video Timing Controller LogiCORE IP Product Guide,” PG016. https://docs.amd.com/r/en-US/pg016_v_tc.
AMD, “AXI4-Stream to Video Out LogiCORE IP Product Guide,” PG044. https://docs.amd.com/r/en-US/pg044_v_axis_vid_out. 

International Telecommunication Union, “Studio Encoding Parameters of Digital Television for Standard 4:3 and Wide-Screen 16:9 Aspect Ratios,” Recommendation ITU-R BT.601-7, 2011. https://www.itu.int/rec/R-REC-BT.601/.
