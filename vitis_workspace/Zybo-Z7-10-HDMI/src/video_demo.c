#include "xgpio.h"
#include "video_demo.h"
#include "video_capture/video_capture.h"
#include "display_ctrl/display_ctrl.h"
#include "intc/intc.h"
#include <stdio.h>
#include "xuartps.h"
#include "math.h"
#include <ctype.h>
#include <stdlib.h>
#include "xil_types.h"
#include "xil_cache.h"
#include "timer_ps/timer_ps.h"
#include "xparameters.h"

#include "xil_cache.h"

/*
 * XPAR redefines
 */
#define DYNCLK_BASEADDR 		XPAR_AXI_DYNCLK_0_S_AXI_LITE_BASEADDR
#define VDMA_ID 				XPAR_AXIVDMA_0_DEVICE_ID
#define HDMI_OUT_VTC_ID 		XPAR_V_TC_OUT_DEVICE_ID
#define HDMI_IN_VTC_ID 			XPAR_V_TC_IN_DEVICE_ID
#define HDMI_IN_GPIO_ID 		XPAR_AXI_GPIO_VIDEO_DEVICE_ID
#define HDMI_IN_VTC_IRPT_ID 	XPAR_FABRIC_V_TC_IN_IRQ_INTR
#define HDMI_IN_GPIO_IRPT_ID 	XPAR_FABRIC_AXI_GPIO_VIDEO_IP2INTC_IRPT_INTR
#define SCU_TIMER_ID 			XPAR_SCUTIMER_DEVICE_ID
#define UART_BASEADDR 			XPAR_PS7_UART_1_BASEADDR
#define GPIO_CONTROLS_ID 		XPAR_AXI_GPIO_CONTROLS_DEVICE_ID
#define SWITCH_THRESHOLD		128
/*
 * Display and Video Driver structs
 */
DisplayCtrl dispCtrl;
XAxiVdma vdma;
VideoCapture videoCapt;//no need for volatile because the videoCapt's state is either checked just one time
XGpio gpioControls;	   //in functions VideoStart and VideoStop, or (in the DemoGetInactiveFrame function) the worst case scenario is
                       //losing the frame with the inverted colors of the frame gotten from the disconnected input
INTC intc;
char fRefresh; //flag used to trigger a refresh of the Menu on video detect

/*
 * Framebuffers for video data
 */
u8 frameBuf[DISPLAY_NUM_FRAMES][DEMO_MAX_FRAME] __attribute__((aligned(0x20)));
u8 *pFrames[DISPLAY_NUM_FRAMES]; //array of pointers to the frame buffers

/*
 * Interrupt vector table
 */
const ivt_t ivt[] = {
	videoGpioIvt(HDMI_IN_GPIO_IRPT_ID, &videoCapt),
	videoVtcIvt(HDMI_IN_VTC_IRPT_ID, &(videoCapt.vtc))
};

/* ------------------------------------------------------------ */
/*				Procedure Definitions							*/
/* ------------------------------------------------------------ */

int main(void)
{
	DemoInitialize();

	DemoRun();

	return 0;
}


void DemoInitialize()
{
	int Status;
	XAxiVdma_Config *vdmaConfig;
	int i;


	 // Initialize an array of pointers to the 3 frame buffers
	for (i = 0; i < DISPLAY_NUM_FRAMES; i++)
	{
		pFrames[i] = frameBuf[i];
	}


	TimerInitialize(SCU_TIMER_ID);


	// Initialize VDMA driver

	vdmaConfig = XAxiVdma_LookupConfig(VDMA_ID);
	if (!vdmaConfig)
	{
		xil_printf("No video DMA found for ID %d\r\n", VDMA_ID);
		return;
	}
	Status = XAxiVdma_CfgInitialize(&vdma, vdmaConfig, vdmaConfig->BaseAddress);
	if (Status != XST_SUCCESS)
	{
		xil_printf("VDMA Configuration Initialization failed %d\r\n", Status);
		return;
	}


	 // Initialize the Display controller and start it

	Status = DisplayInitialize(&dispCtrl, &vdma, HDMI_OUT_VTC_ID, DYNCLK_BASEADDR, pFrames, DEMO_STRIDE);
	if (Status != XST_SUCCESS)
	{
		xil_printf("Display Ctrl initialization failed during demo initialization%d\r\n", Status);
		return;
	}
	Status = DisplayStart(&dispCtrl);
	if (Status != XST_SUCCESS)
	{
		xil_printf("Couldn't start display during demo initialization%d\r\n", Status);
		return;
	}


	 // Initialize the Interrupt controller and start it.

	Status = fnInitInterruptController(&intc);
	if(Status != XST_SUCCESS) {
		xil_printf("Error initializing interrupts");
		return;
	}
	fnEnableInterrupts(&intc, &ivt[0], sizeof(ivt)/sizeof(ivt[0]));


	  //Initialize the Video Capture device

	Status = VideoInitialize(&videoCapt, &intc, &vdma, HDMI_IN_GPIO_ID, HDMI_IN_VTC_ID, HDMI_IN_VTC_IRPT_ID, pFrames, DEMO_STRIDE, DEMO_START_ON_DET);
	if (Status != XST_SUCCESS)
	{
		xil_printf("Video Ctrl initialization failed during demo initialization%d\r\n", Status);
		return;
	}


	//Set the Video Detect callback to trigger the menu to reset, displaying the new detected resolution

	VideoSetCallback(&videoCapt, DemoISR, &fRefresh);

	DemoPrintTest(dispCtrl.framePtr[dispCtrl.curFrame], dispCtrl.vMode.width, dispCtrl.vMode.height, dispCtrl.stride, DEMO_PATTERN_1);
	Status = XGpio_Initialize(&gpioControls, GPIO_CONTROLS_ID);

	if(Status != XST_SUCCESS){
		xil_printf("AXI GPIO initialization was not successful.");
		return;
	}

	// 4 Switch Input
	XGpio_SetDataDirection(&gpioControls, 1, 0xF);
	// 4 LED Output
	XGpio_SetDataDirection(&gpioControls, 2, 0x0);
	XGpio_DiscreteWrite(&gpioControls, 2, 0x0);
	return;
}


void DemoRun()
{
	int nextFrame = 0;
	char userInput = 0;
	u8 threshold = 128;
	u32 switchVal;

	// Flush UART FIFO
	while (XUartPs_IsReceiveData(UART_BASEADDR))
	{
		XUartPs_ReadReg(UART_BASEADDR, XUARTPS_FIFO_OFFSET);
	}

	while (userInput != 'q')
	{
		fRefresh = 0;
		DemoPrintMenu();

		// Wait for data on UART
		while (!XUartPs_IsReceiveData(UART_BASEADDR) && !fRefresh)
		{}

		// Store the first character in the UART receive FIFO and echo it */
		if (XUartPs_IsReceiveData(UART_BASEADDR))
		{
			userInput = XUartPs_ReadReg(UART_BASEADDR, XUARTPS_FIFO_OFFSET);
			xil_printf("%c", userInput);
		}
		else  //Refresh triggered by video detect interrupt
		{
			userInput = 'r';
		}

		switch (userInput)
		{
		case '1':
			DemoChangeRes();
			break;
		case '2':
			nextFrame = dispCtrl.curFrame + 1;
			if (nextFrame >= DISPLAY_NUM_FRAMES)
			{
				nextFrame = 1;
			}
			DisplayChangeFrame(&dispCtrl, nextFrame);
			break;
		case '3':
			DemoPrintTest(pFrames[dispCtrl.curFrame], dispCtrl.vMode.width, dispCtrl.vMode.height, DEMO_STRIDE, DEMO_PATTERN_0);
			break;
		case '4':
			DemoPrintTest(pFrames[dispCtrl.curFrame], dispCtrl.vMode.width, dispCtrl.vMode.height, DEMO_STRIDE, DEMO_PATTERN_1);
			break;
		case '5':
			if (videoCapt.state == VIDEO_STREAMING)
				VideoStop(&videoCapt);
			else
				VideoStart(&videoCapt);
			break;
		case '6':
			nextFrame = videoCapt.curFrame + 1;
			if (nextFrame >= DISPLAY_NUM_FRAMES)
			{
				nextFrame = 1;
			}
			VideoChangeFrame(&videoCapt, nextFrame);
			break;
		case '7':
			Xil_DCacheDisable();
			nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);
//			nextFrame = videoCapt.curFrame + 1;
//			if (nextFrame >= DISPLAY_NUM_FRAMES)
//			{
//				nextFrame = 1;
//			}
			VideoStop(&videoCapt);
			DemoInvertFrame(pFrames[videoCapt.curFrame], pFrames[nextFrame], videoCapt.timing.HActiveVideo, videoCapt.timing.VActiveVideo, DEMO_STRIDE);
			VideoStart(&videoCapt);
			DisplayChangeFrame(&dispCtrl, nextFrame);
			Xil_DCacheEnable();
			break;
		case '8':
			nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);
//			nextFrame = videoCapt.curFrame + 1;
//			if (nextFrame >= DISPLAY_NUM_FRAMES)
//			{
//				nextFrame = 1;
//			}
			VideoStop(&videoCapt);
			DemoScaleFrame(pFrames[videoCapt.curFrame], pFrames[nextFrame], videoCapt.timing.HActiveVideo, videoCapt.timing.VActiveVideo, dispCtrl.vMode.width, dispCtrl.vMode.height, DEMO_STRIDE);
			VideoStart(&videoCapt);
			DisplayChangeFrame(&dispCtrl, nextFrame);
			break;
		case '9':
			if (videoCapt.state == VIDEO_DISCONNECTED)
			{
				xil_printf("\n\rNo HDMI input detected.");
				TimerDelay(500000);
				break;
			}
			nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);

			VideoStop(&videoCapt);

			DemoGrayscaleFrame(
					pFrames[videoCapt.curFrame],
					pFrames[nextFrame],
					videoCapt.timing.HActiveVideo, // Width
					videoCapt.timing.VActiveVideo, // Height
					DEMO_STRIDE
			);

			VideoStart(&videoCapt);
			DisplayChangeFrame(&dispCtrl, nextFrame);
			break;
		case 'a':
			if (videoCapt.state == VIDEO_DISCONNECTED)
			    {
			        xil_printf("\n\rNo HDMI input detected.");
			        TimerDelay(500000);
			        break;
			    }

			    threshold = DemoReadThreshold();

			    nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);

			    VideoStop(&videoCapt);

			    DemoThresholdFrame(
			        pFrames[videoCapt.curFrame],
			        pFrames[nextFrame],
			        videoCapt.timing.HActiveVideo,
			        videoCapt.timing.VActiveVideo,
			        DEMO_STRIDE,
			        threshold
			    );

			    VideoStart(&videoCapt);
			    DisplayChangeFrame(&dispCtrl, nextFrame);
			break;
		case 'b':
			if (videoCapt.state == VIDEO_DISCONNECTED)
			    {
			        xil_printf("\n\rNo HDMI input detected.");
			        TimerDelay(500000);
			        break;
			    }

			    nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);

			    VideoStop(&videoCapt);

			    DemoSobelFrame(
			        pFrames[videoCapt.curFrame],
			        pFrames[nextFrame],
			        videoCapt.timing.HActiveVideo,
			        videoCapt.timing.VActiveVideo,
			        DEMO_STRIDE
			    );

			    VideoStart(&videoCapt);
			    DisplayChangeFrame(&dispCtrl, nextFrame);
			break;
		case 'c':
			switchVal = XGpio_DiscreteRead(&gpioControls, 1) & 0x3;
			XGpio_DiscreteWrite(&gpioControls, 2, 1U << switchVal);

			if (videoCapt.state == VIDEO_DISCONNECTED){
				xil_printf("\n\rNo HDMI input detected.");
				TimerDelay(500000);
				break;
			}

			switch (switchVal){
				case 0: // Regular HDMI
					xil_printf("\n\rNormal HDMI");

					if(videoCapt.state != VIDEO_STREAMING){
						VideoStart(&videoCapt);
					}

					DisplayChangeFrame(&dispCtrl, videoCapt.curFrame);
					break;

				case 1: // Gray
					xil_printf("\n\rGrayscale");
					nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);
					VideoStop(&videoCapt);

					DemoGrayscaleFrame(pFrames[videoCapt.curFrame], pFrames[nextFrame], videoCapt.timing.HActiveVideo, videoCapt.timing.VActiveVideo, DEMO_STRIDE);
					VideoStart(&videoCapt);
					DisplayChangeFrame(&dispCtrl, nextFrame);
					break;

				case 2: // binary
					xil_printf("\n\rThreshold level %d", SWITCH_THRESHOLD);
					nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);
					VideoStop(&videoCapt);

					DemoThresholdFrame(pFrames[videoCapt.curFrame], pFrames[nextFrame], videoCapt.timing.HActiveVideo, videoCapt.timing.VActiveVideo, DEMO_STRIDE, SWITCH_THRESHOLD);

					VideoStart(&videoCapt);
					DisplayChangeFrame(&dispCtrl, nextFrame);
					break;

				case 3:
					xil_printf("\n\rSobel Edge Detection");
					nextFrame = DemoGetInactiveFrame(&dispCtrl, &videoCapt);

					VideoStop(&videoCapt);

					DemoSobelFrame(pFrames[videoCapt.curFrame], pFrames[nextFrame], videoCapt.timing.HActiveVideo, videoCapt.timing.VActiveVideo, DEMO_STRIDE);
					 VideoStart(&videoCapt);
					 DisplayChangeFrame(&dispCtrl, nextFrame);
				break;
			}
			TimerDelay(500000);
			break;
		case 'q':
			break;
		case 'r':
			break;
		default :
			xil_printf("\n\rInvalid Selection");
			TimerDelay(500000);
		}
	}

	return;
}

void DemoPrintMenu()
{
	xil_printf("\x1B[H"); //Set cursor to top left of terminal
	xil_printf("\x1B[2J"); //Clear terminal
	xil_printf("**************************************************\n\r");
	xil_printf("*                ZYBO Video Demo                 *\n\r");
	xil_printf("**************************************************\n\r");
	xil_printf("*Display Resolution: %28s*\n\r", dispCtrl.vMode.label);
	printf("*Display Pixel Clock Freq. (MHz): %15.3f*\n\r", dispCtrl.pxlFreq);
	xil_printf("*Display Frame Index: %27d*\n\r", dispCtrl.curFrame);
	if (videoCapt.state == VIDEO_DISCONNECTED) xil_printf("*Video Capture Resolution: %22s*\n\r", "!HDMI UNPLUGGED!");
	else xil_printf("*Video Capture Resolution: %17dx%-4d*\n\r", videoCapt.timing.HActiveVideo, videoCapt.timing.VActiveVideo);
	xil_printf("*Video Frame Index: %29d*\n\r", videoCapt.curFrame);
	xil_printf("**************************************************\n\r");
	xil_printf("\n\r");
	xil_printf("1 - Change Display Resolution\n\r");
	xil_printf("2 - Change Display Framebuffer Index\n\r");
	xil_printf("3 - Print Blended Test Pattern to Display Framebuffer\n\r");
	xil_printf("4 - Print Color Bar Test Pattern to Display Framebuffer\n\r");
	xil_printf("5 - Start/Stop Video stream into Video Framebuffer\n\r");
	xil_printf("6 - Change Video Framebuffer Index\n\r");
	xil_printf("7 - Grab Video Frame and invert colors\n\r");
	xil_printf("8 - Grab Video Frame and scale to Display resolution\n\r");
	xil_printf("9 - Grab Video Frame and convert to grayscale\n\r");
	xil_printf("a - Grab Video Frame and apply binary threshold\n\r");
	xil_printf("b - Grab Video Frame and apply Sobel edge detection\n\r");
	xil_printf("c - Image-Processing Mode by hardware switches\n\r");
	xil_printf("q - Quit\n\r");
	xil_printf("\n\r");
	xil_printf("\n\r");
	xil_printf("Enter a selection:");
}


void DemoChangeRes()
{
	int fResSet = 0;
	int status;
	char userInput = 0;

	/* Flush UART FIFO */
	while (XUartPs_IsReceiveData(UART_BASEADDR))
	{
		XUartPs_ReadReg(UART_BASEADDR, XUARTPS_FIFO_OFFSET);
	}

	while (!fResSet)
	{
		DemoCRMenu();

		/* Wait for data on UART */
		while (!XUartPs_IsReceiveData(UART_BASEADDR))
		{}

		/* Store the first character in the UART recieve FIFO and echo it */
		userInput = XUartPs_ReadReg(UART_BASEADDR, XUARTPS_FIFO_OFFSET);
		xil_printf("%c", userInput);
		status = XST_SUCCESS;
		switch (userInput)
		{
		case '1':
			status = DisplayStop(&dispCtrl);
			DisplaySetMode(&dispCtrl, &VMODE_640x480);
			DisplayStart(&dispCtrl);
			fResSet = 1;
			break;
		case '2':
			status = DisplayStop(&dispCtrl);
			DisplaySetMode(&dispCtrl, &VMODE_800x600);
			DisplayStart(&dispCtrl);
			fResSet = 1;
			break;
		case '3':
			status = DisplayStop(&dispCtrl);
			DisplaySetMode(&dispCtrl, &VMODE_1280x720);
			DisplayStart(&dispCtrl);
			fResSet = 1;
			break;
		case '4':
			status = DisplayStop(&dispCtrl);
			DisplaySetMode(&dispCtrl, &VMODE_1280x1024);
			DisplayStart(&dispCtrl);
			fResSet = 1;
			break;
		case '5':
			status = DisplayStop(&dispCtrl);
			DisplaySetMode(&dispCtrl, &VMODE_1600x900);
			DisplayStart(&dispCtrl);
			fResSet = 1;
			break;
		case '6':
			status = DisplayStop(&dispCtrl);
			DisplaySetMode(&dispCtrl, &VMODE_1920x1080);
			DisplayStart(&dispCtrl);
			fResSet = 1;
			break;
		case 'q':
			fResSet = 1;
			break;
		default :
			xil_printf("\n\rInvalid Selection");
			TimerDelay(500000);
		}
		if (status == XST_DMA_ERROR)
		{
			xil_printf("\n\rWARNING: AXI VDMA Error detected and cleared\n\r");
		}
	}
}

void DemoCRMenu()
{
	xil_printf("\x1B[H"); //Set cursor to top left of terminal
	xil_printf("\x1B[2J"); //Clear terminal
	xil_printf("**************************************************\n\r");
	xil_printf("*                ZYBO Video Demo                 *\n\r");
	xil_printf("**************************************************\n\r");
	xil_printf("*Current Resolution: %28s*\n\r", dispCtrl.vMode.label);
	printf("*Pixel Clock Freq. (MHz): %23.3f*\n\r", dispCtrl.pxlFreq);
	xil_printf("**************************************************\n\r");
	xil_printf("\n\r");
	xil_printf("1 - %s\n\r", VMODE_640x480.label);
	xil_printf("2 - %s\n\r", VMODE_800x600.label);
	xil_printf("3 - %s\n\r", VMODE_1280x720.label);
	xil_printf("4 - %s\n\r", VMODE_1280x1024.label);
	xil_printf("5 - %s\n\r", VMODE_1600x900.label);
	xil_printf("6 - %s\n\r", VMODE_1920x1080.label);
	xil_printf("q - Quit (don't change resolution)\n\r");
	xil_printf("\n\r");
	xil_printf("Select a new resolution:");
}

int DemoGetInactiveFrame(DisplayCtrl *DispCtrlPtr, VideoCapture *VideoCaptPtr)
{
	int i;
	for (i=1; i<DISPLAY_NUM_FRAMES; i++)
	{
		if (DispCtrlPtr->curFrame == i && DispCtrlPtr->state == DISPLAY_RUNNING)
		{
			continue;
		}
		else if (VideoCaptPtr->curFrame == i && VideoCaptPtr->state == VIDEO_STREAMING)
		{
			continue;
		}
		else
		{
			return i;
		}
	}
	xil_printf("Unreachable error state reached. All buffers are in use.\r\n");
}

void DemoInvertFrame(u8 *srcFrame, u8 *destFrame, u32 width, u32 height, u32 stride)
{
	u32 xcoi, ycoi;
	u32 lineStart = 0;
	Xil_DCacheInvalidateRange((unsigned int) srcFrame, DEMO_MAX_FRAME);
	for(ycoi = 0; ycoi < height; ycoi++)
	{
		for(xcoi = 0; xcoi < (width * 3); xcoi+=3)
		{
			destFrame[xcoi + lineStart] = ~srcFrame[xcoi + lineStart];         //Red
			destFrame[xcoi + lineStart + 1] = ~srcFrame[xcoi + lineStart + 1]; //Blue
			destFrame[xcoi + lineStart + 2] = ~srcFrame[xcoi + lineStart + 2]; //Green
		}
		lineStart += stride;
	}
	/*
	 * Flush the framebuffer memory range to ensure changes are written to the
	 * actual memory, and therefore accessible by the VDMA.
	 */
	Xil_DCacheFlushRange((unsigned int) destFrame, DEMO_MAX_FRAME);
}

void DemoGrayscaleFrame(
    u8 *srcFrame,
    u8 *destFrame,
    u32 width,
    u32 height,
    u32 stride
)
{
    u32 xcoi;
    u32 ycoi;
    u32 lineStart = 0;
    u32 gray;

    /*
     * Ensure the CPU reads the frame most recently written by VDMA.
     */
    Xil_DCacheInvalidateRange(
        (unsigned int)srcFrame,
        DEMO_MAX_FRAME
    );

    for (ycoi = 0; ycoi < height; ycoi++)
    {
        for (xcoi = 0; xcoi < (width * 3); xcoi += 3)
        {
            /*
             * The demo stores each pixel as:
             * byte 0 = red
             * byte 1 = blue
             * byte 2 = green
             *
             * Integer approximation of:
             * gray = 0.299R + 0.114B + 0.587G
             */
            gray =
                (77  * srcFrame[lineStart + xcoi]) +
                (29  * srcFrame[lineStart + xcoi + 1]) +
                (150 * srcFrame[lineStart + xcoi + 2]);

            gray >>= 8;

            destFrame[lineStart + xcoi]     = (u8)gray;
            destFrame[lineStart + xcoi + 1] = (u8)gray;
            destFrame[lineStart + xcoi + 2] = (u8)gray;
        }

        lineStart += stride;
    }

    /*
     * Ensure VDMA can see the pixels written by the CPU.
     */
    Xil_DCacheFlushRange(
        (unsigned int)destFrame,
        DEMO_MAX_FRAME
    );
}
u8 DemoReadThreshold(void)
{
    char input[4];
    int count = 0;
    int value;
    char receivedCharacter;

    /*
     * Remove any characters left in the UART receive FIFO.
     */
    while (XUartPs_IsReceiveData(UART_BASEADDR))
    {
        XUartPs_ReadReg(UART_BASEADDR, XUARTPS_FIFO_OFFSET);
    }

    xil_printf("\n\rEnter a threshold from 0 to 255: ");

    while (1)
    {
        while (!XUartPs_IsReceiveData(UART_BASEADDR))
        {
        }

        receivedCharacter =
            (char)XUartPs_ReadReg(
                UART_BASEADDR,
                XUARTPS_FIFO_OFFSET
            );

        /*
         * Finish when Enter is pressed and at least one digit
         * has been received.
         */
        if (receivedCharacter == '\r' ||
            receivedCharacter == '\n')
        {
            if (count > 0)
            {
                break;
            }

            continue;
        }

        /*
         * Support Backspace.
         */
        if (receivedCharacter == '\b' ||
            receivedCharacter == 127)
        {
            if (count > 0)
            {
                count--;
                xil_printf("\b \b");
            }

            continue;
        }

        /*
         * Accept no more than three numeric characters.
         */
        if (receivedCharacter >= '0' &&
            receivedCharacter <= '9' &&
            count < 3)
        {
            input[count] = receivedCharacter;
            count++;

            xil_printf("%c", receivedCharacter);
        }
    }

    input[count] = '\0';
    value = atoi(input);

    if (value > 255)
    {
        value = 255;
    }

    xil_printf("\n\rApplying threshold: %d\n\r", value);

    /*
     * Allow a possible second newline character to arrive,
     * then remove it from the FIFO.
     */
    TimerDelay(10000);

    while (XUartPs_IsReceiveData(UART_BASEADDR))
    {
        XUartPs_ReadReg(UART_BASEADDR, XUARTPS_FIFO_OFFSET);
    }

    return (u8)value;
}

void DemoThresholdFrame(u8 *srcFrame, u8 *destFrame, u32 width, u32 height, u32 stride, u8 threshold){
    u32 xi;
    u32 yi;
    u32 lineStart = 0;
    u32 gray;
    u8 outputValue;

    Xil_DCacheInvalidateRange(
        (unsigned int)srcFrame,
        DEMO_MAX_FRAME
    );

    for (yi = 0; yi < height; yi++)
    {
        for (xi = 0; xi < (width * 3); xi += 3)
        {
            gray =
                (77  * srcFrame[lineStart + xi]) +
                (29  * srcFrame[lineStart + xi + 1]) +
                (150 * srcFrame[lineStart + xi + 2]);

            gray >>= 8;

            if (gray >= threshold)
            {
                outputValue = 255;
            }
            else
            {
                outputValue = 0;
            }

            destFrame[lineStart + xi]     = outputValue;
            destFrame[lineStart + xi + 1] = outputValue;
            destFrame[lineStart + xi + 2] = outputValue;
        }

        lineStart += stride;
    }

    Xil_DCacheFlushRange(
        (unsigned int)destFrame,
        DEMO_MAX_FRAME
    );
}

static u8 DemoGetPixelBrightness(u8 *frame, u32 pixelIndex)
{
    u32 brightness;

    brightness =
        (77  * frame[pixelIndex]) +
        (29  * frame[pixelIndex + 1]) +
        (150 * frame[pixelIndex + 2]);

    return (u8)(brightness >> 8);
}

void DemoSobelFrame(u8 *srcFrame, u8 *destFrame, u32 width, u32 height, u32 stride){
    u32 x;
    u32 y;
    u32 destinationIndex;
    u32 xOffset;
    u32 rowAbove;
    u32 rowCurrent;
    u32 rowBelow;

    u32 g00, g01, g02;
    u32 g10,      g12;
    u32 g20, g21, g22;

    int gradientX;
    int gradientY;
    int magnitude;
    u8 outputValue;

    Xil_DCacheInvalidateRange(
        (unsigned int)srcFrame,
        DEMO_MAX_FRAME
    );

    for (y = 0; y < height; y++)
    {
        for (x = 0; x < width; x++)
        {
            destinationIndex = (y * stride) + (x * 3);

            /*
             * A 3x3 Sobel window cannot be centered on the
             * outside border, so make the border black.
             */
            if (x == 0 ||
                y == 0 ||
                x == (width - 1) ||
                y == (height - 1))
            {
                outputValue = 0;
            }
            else
            {
                rowAbove   = (y - 1) * stride;
                rowCurrent = y * stride;
                rowBelow   = (y + 1) * stride;
                xOffset    = x * 3;

                g00 = DemoGetPixelBrightness(
                    srcFrame, rowAbove + xOffset - 3
                );

                g01 = DemoGetPixelBrightness(
                    srcFrame, rowAbove + xOffset
                );

                g02 = DemoGetPixelBrightness(
                    srcFrame, rowAbove + xOffset + 3
                );

                g10 = DemoGetPixelBrightness(
                    srcFrame, rowCurrent + xOffset - 3
                );

                g12 = DemoGetPixelBrightness(
                    srcFrame, rowCurrent + xOffset + 3
                );

                g20 = DemoGetPixelBrightness(
                    srcFrame, rowBelow + xOffset - 3
                );

                g21 = DemoGetPixelBrightness(
                    srcFrame, rowBelow + xOffset
                );

                g22 = DemoGetPixelBrightness(
                    srcFrame, rowBelow + xOffset + 3
                );

                /*
                 * Horizontal Sobel kernel:
                 *
                 * -1  0  1
                 * -2  0  2
                 * -1  0  1
                 */
                gradientX =
                    -(int)g00 + (int)g02
                    - (2 * (int)g10) + (2 * (int)g12)
                    - (int)g20 + (int)g22;

                /*
                 * Vertical Sobel kernel:
                 *
                 *  1  2  1
                 *  0  0  0
                 * -1 -2 -1
                 */
                gradientY =
                    (int)g00 + (2 * (int)g01) + (int)g02
                    - (int)g20 - (2 * (int)g21) - (int)g22;

                if (gradientX < 0)
                {
                    gradientX = -gradientX;
                }

                if (gradientY < 0)
                {
                    gradientY = -gradientY;
                }

                /*
                 * Approximate gradient magnitude without a costly
                 * square root.
                 */
                magnitude = gradientX + gradientY;

                if (magnitude > 255)
                {
                    magnitude = 255;
                }

                outputValue = (u8)magnitude;
            }

            destFrame[destinationIndex]     = outputValue;
            destFrame[destinationIndex + 1] = outputValue;
            destFrame[destinationIndex + 2] = outputValue;
        }
    }

    Xil_DCacheFlushRange(
        (unsigned int)destFrame,
        DEMO_MAX_FRAME
    );
}
/*
 * Bilinear interpolation algorithm. Assumes both frames have the same stride.
 */
void DemoScaleFrame(u8 *srcFrame, u8 *destFrame, u32 srcWidth, u32 srcHeight, u32 destWidth, u32 destHeight, u32 stride)
{
	float xInc, yInc; // Width/height of a destination frame pixel in the source frame coordinate system
	float xcoSrc, ycoSrc; // Location of the destination pixel being operated on in the source frame coordinate system
	float x1y1, x2y1, x1y2, x2y2; //Used to store the color data of the four nearest source pixels to the destination pixel
	int ix1y1, ix2y1, ix1y2, ix2y2; //indexes into the source frame for the four nearest source pixels to the destination pixel
	float xDist, yDist; //distances between destination pixel and x1y1 source pixels in source frame coordinate system

	int xcoDest, ycoDest; // Location of the destination pixel being operated on in the destination coordinate system
	int iy1; //Used to store the index of the first source pixel in the line with y1
	int iDest; //index of the pixel data in the destination frame being operated on

	int i;

	xInc = ((float) srcWidth - 1.0) / ((float) destWidth);
	yInc = ((float) srcHeight - 1.0) / ((float) destHeight);

	ycoSrc = 0.0;
	for (ycoDest = 0; ycoDest < destHeight; ycoDest++)
	{
		iy1 = ((int) ycoSrc) * stride;
		yDist = ycoSrc - ((float) ((int) ycoSrc));

		/*
		 * Save some cycles in the loop below by presetting the destination
		 * index to the first pixel in the current line
		 */
		iDest = ycoDest * stride;

		xcoSrc = 0.0;
		for (xcoDest = 0; xcoDest < destWidth; xcoDest++)
		{
			ix1y1 = iy1 + ((int) xcoSrc) * 3;
			ix2y1 = ix1y1 + 3;
			ix1y2 = ix1y1 + stride;
			ix2y2 = ix1y1 + stride + 3;

			xDist = xcoSrc - ((float) ((int) xcoSrc));

			/*
			 * For loop handles all three colors
			 */
			for (i = 0; i < 3; i++)
			{
				x1y1 = (float) srcFrame[ix1y1 + i];
				x2y1 = (float) srcFrame[ix2y1 + i];
				x1y2 = (float) srcFrame[ix1y2 + i];
				x2y2 = (float) srcFrame[ix2y2 + i];

				/*
				 * Bilinear interpolation function
				 */
				destFrame[iDest] = (u8) ((1.0-yDist)*((1.0-xDist)*x1y1+xDist*x2y1) + yDist*((1.0-xDist)*x1y2+xDist*x2y2));
				iDest++;
			}
			xcoSrc += xInc;
		}
		ycoSrc += yInc;
	}

	/*
	 * Flush the framebuffer memory range to ensure changes are written to the
	 * actual memory, and therefore accessible by the VDMA.
	 */
	Xil_DCacheFlushRange((unsigned int) destFrame, DEMO_MAX_FRAME);

	return;
}

void DemoPrintTest(u8 *frame, u32 width, u32 height, u32 stride, int pattern)
{
	u32 xcoi, ycoi;
	u32 iPixelAddr;
	u8 wRed, wBlue, wGreen;
	u32 wCurrentInt;
	double fRed, fBlue, fGreen, fColor;
	u32 xLeft, xMid, xRight, xInt;
	u32 yMid, yInt;
	double xInc, yInc;


	switch (pattern)
	{
	case DEMO_PATTERN_0:

		xInt = width / 4; //Four intervals, each with width/4 pixels
		xLeft = xInt * 3;
		xMid = xInt * 2 * 3;
		xRight = xInt * 3 * 3;
		xInc = 256.0 / ((double) xInt); //256 color intensities are cycled through per interval (overflow must be caught when color=256.0)

		yInt = height / 2; //Two intervals, each with width/2 lines
		yMid = yInt;
		yInc = 256.0 / ((double) yInt); //256 color intensities are cycled through per interval (overflow must be caught when color=256.0)

		fBlue = 0.0;
		fRed = 256.0;
		for(xcoi = 0; xcoi < (width*3); xcoi+=3)
		{
			/*
			 * Convert color intensities to integers < 256, and trim values >=256
			 */
			wRed = (fRed >= 256.0) ? 255 : ((u8) fRed);
			wBlue = (fBlue >= 256.0) ? 255 : ((u8) fBlue);
			iPixelAddr = xcoi;
			fGreen = 0.0;
			for(ycoi = 0; ycoi < height; ycoi++)
			{

				wGreen = (fGreen >= 256.0) ? 255 : ((u8) fGreen);
				frame[iPixelAddr] = wRed;
				frame[iPixelAddr + 1] = wBlue;
				frame[iPixelAddr + 2] = wGreen;
				if (ycoi < yMid)
				{
					fGreen += yInc;
				}
				else
				{
					fGreen -= yInc;
				}

				/*
				 * This pattern is printed one vertical line at a time, so the address must be incremented
				 * by the stride instead of just 1.
				 */
				iPixelAddr += stride;
			}

			if (xcoi < xLeft)
			{
				fBlue = 0.0;
				fRed -= xInc;
			}
			else if (xcoi < xMid)
			{
				fBlue += xInc;
				fRed += xInc;
			}
			else if (xcoi < xRight)
			{
				fBlue -= xInc;
				fRed -= xInc;
			}
			else
			{
				fBlue += xInc;
				fRed = 0;
			}
		}
		/*
		 * Flush the framebuffer memory range to ensure changes are written to the
		 * actual memory, and therefore accessible by the VDMA.
		 */
		Xil_DCacheFlushRange((unsigned int) frame, DEMO_MAX_FRAME);
		break;
	case DEMO_PATTERN_1:

		xInt = width / 7; //Seven intervals, each with width/7 pixels
		xInc = 256.0 / ((double) xInt); //256 color intensities per interval. Notice that overflow is handled for this pattern.

		fColor = 0.0;
		wCurrentInt = 1;
		for(xcoi = 0; xcoi < (width*3); xcoi+=3)
		{

			/*
			 * Just draw white in the last partial interval (when width is not divisible by 7)
			 */
			if (wCurrentInt > 7)
			{
				wRed = 255;
				wBlue = 255;
				wGreen = 255;
			}
			else
			{
				if (wCurrentInt & 0b001)
					wRed = (u8) fColor;
				else
					wRed = 0;

				if (wCurrentInt & 0b010)
					wBlue = (u8) fColor;
				else
					wBlue = 0;

				if (wCurrentInt & 0b100)
					wGreen = (u8) fColor;
				else
					wGreen = 0;
			}

			iPixelAddr = xcoi;

			for(ycoi = 0; ycoi < height; ycoi++)
			{
				frame[iPixelAddr] = wRed;
				frame[iPixelAddr + 1] = wBlue;
				frame[iPixelAddr + 2] = wGreen;
				/*
				 * This pattern is printed one vertical line at a time, so the address must be incremented
				 * by the stride instead of just 1.
				 */
				iPixelAddr += stride;
			}

			fColor += xInc;
			if (fColor >= 256.0)
			{
				fColor = 0.0;
				wCurrentInt++;
			}
		}
		/*
		 * Flush the framebuffer memory range to ensure changes are written to the
		 * actual memory, and therefore accessible by the VDMA.
		 */
		Xil_DCacheFlushRange((unsigned int) frame, DEMO_MAX_FRAME);
		break;
	default :
		xil_printf("Error: invalid pattern passed to DemoPrintTest");
	}
}

void DemoISR(void *callBackRef, void *pVideo)
{
	char *data = (char *) callBackRef;
	*data = 1; //set fRefresh to 1
}


