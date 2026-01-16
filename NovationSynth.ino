#include <Audio.h>
// setup teensy touchscreen. if not used, comment out the #define USE_TOUCHSCREEN line below
#define USE_TOUCHSCREEN 1

#ifdef USE_TOUCHSCREEN
#include "saw.c"
#include "square.c"
#include "sine.c"
#endif

// set SYNTH_DEBUG to enable debug logging (0=none,1=some,2=all messages)
#define SYNTH_DEBUG 0

// define which audio board/DAC is used
// 0 = teensy audio board
// 1 = PT8211 DAC
// 2 = MAX98357 DAC
#define AUDIO_BOARD_TYPE 0
// the mqs could be easily used if desired

//int ledPin = 13;

#include <SD.h>
#include <SPI.h>
File myFile;

// hardwired pots. if not used, comment out the #define lines below
#define VOLUMEPIN A1
#define FILTERPIN A16
#define RESONANCEPIN A15

bool sdcard_enabled=true;

#ifdef USE_TOUCHSCREEN
#include <ILI9341_t3.h>
#include <font_Arial.h> // from ILI9341_t3
#include <font_ArialBold.h> // from ILI9341_t3
#include <XPT2046_Touchscreen.h>

#define SD_CS 10
#define CS_PIN  6 // Touch

// For optimized ILI9341_t3 library
#define TFT_DC      9
#define TFT_CS      5
#define TFT_RST    255  // 255 = unused, connect to 3.3V
#define TFT_MOSI    11
#define TFT_SCLK    13
#define TFT_MISO    12
//ILI9341_t3 tft = ILI9341_t3(TFT_CS, TFT_DC, TFT_RST, TFT_MOSI, TFT_SCLK, TFT_MISO);

XPT2046_Touchscreen ts(CS_PIN);
#define TIRQ_PIN  255 //2
//XPT2046_Touchscreen ts(CS_PIN);  // Param 2 - NULL - No interrupts
//XPT2046_Touchscreen ts(CS_PIN, 255);  // Param 2 - 255 - No interrupts
//XPT2046_Touchscreen ts(CS_PIN, TIRQ_PIN);  // Param 2 - Touch IRQ Pin - interrupt enabled polling

ILI9341_t3 tft = ILI9341_t3(TFT_CS, TFT_DC);
#endif

// create these particular oled vars regardless so we don't have to put so many ifdefs all over the place
// text updates immediately, text1-4 update periodically via the bottom of the loop.
unsigned long next_oled_update_ms=0;
unsigned long oled_update_ms=200;
String text;
String text1;
String text2;
String text3;
String text4;

String CC_display;
String patch_display;

#include <i2c_t3.h>

// define MIDI channel
#define SYNTH_MIDICHANNEL 1

// inital poly mode (POLY, MONO or PORTAMENTO)
#define SYNTH_INITIALMODE POLY

// define tuning of A4 in Hz
#define SYNTH_TUNING 440

// gain at oscillator/filter input stage (1:1)
// keep low so filter does not saturate with resonance
#define GAIN_OSC 0.7

// gain in final mixer stage for polyphonic mode (4:1)
// (0.25 is the safe value but larger sounds better :) )
//#define GAIN_POLY 1.
#define GAIN_POLY 0.25

// gain in final mixer stage for monophonic modes
//#define GAIN_MONO 1.
#define GAIN_MONO 0.25

// define delay lines for modulation effects
#define DELAY_LENGTH (16*AUDIO_BLOCK_SAMPLES)
short delaylineL[DELAY_LENGTH];
short delaylineR[DELAY_LENGTH];

// audio memory
#define AMEMORY 50

// switch between USB and UART MIDI
#define USB_MIDI 1
#ifdef USB_MIDI

#include "USBHost_t36.h"
USBHost myusb;
USBHub hub1(myusb);
USBHub hub2(myusb);
USBHub hub3(myusb);
MIDIDevice usbMIDI1(myusb);
MIDIDevice usbMIDI2(myusb);
#define SYNTH_SERIAL Serial

#else // 'real' MIDI via UART
#define SYNTH_SERIAL Serial
#include <MIDI.h>
MIDI_CREATE_INSTANCE(HardwareSerial, Serial, MIDI);
#endif

//////////////////////////////////////////////////////////////////////
// Data types and lookup tables
//////////////////////////////////////////////////////////////////////
struct Oscillator {
	AudioSynthWaveform*       wf1;
	AudioSynthWaveform*       wf2;
	AudioSynthWaveform*       wf3;
	AudioFilterStateVariable* filt;
	AudioMixer4*              mix;
	AudioEffectEnvelope*      env;
	AudioEffectEnvelope*      env2;
	int8_t  note;
	uint8_t velocity;
};

// synth architecture in separate file
#include "SynthArch.h"

#define NVOICES 8
Oscillator oscs[NVOICES] = {
	{ &waveform11, &waveform21, &waveform31, &filter1, &mixer1, &envelope1, &filt_env_1, -1, 0 },
	{ &waveform12, &waveform22, &waveform32, &filter2, &mixer2, &envelope2, &filt_env_2, -1, 0 },
	{ &waveform13, &waveform23, &waveform33, &filter3, &mixer3, &envelope3, &filt_env_3, -1, 0 },
	{ &waveform14, &waveform24, &waveform34, &filter4, &mixer4, &envelope4, &filt_env_4, -1, 0 },
	{ &waveform15, &waveform25, &waveform35, &filter5, &mixer5, &envelope5, &filt_env_5, -1, 0 },
	{ &waveform16, &waveform26, &waveform36, &filter6, &mixer6, &envelope6, &filt_env_6, -1, 0 },
	{ &waveform17, &waveform27, &waveform37, &filter7, &mixer7, &envelope7, &filt_env_7, -1, 0 },
	{ &waveform18, &waveform28, &waveform38, &filter8, &mixer8, &envelope8, &filt_env_8, -1, 0 },
};

#define COUNT_OF_WAVEFORMS 13
uint8_t waveforms[COUNT_OF_WAVEFORMS] = {
	WAVEFORM_SINE,
	WAVEFORM_SAWTOOTH,
	WAVEFORM_SQUARE,
	WAVEFORM_TRIANGLE,
	WAVEFORM_ARBITRARY,
	WAVEFORM_PULSE,
	WAVEFORM_SAWTOOTH_REVERSE,
	WAVEFORM_SAMPLE_HOLD,
	WAVEFORM_TRIANGLE_VARIABLE,
	WAVEFORM_BANDLIMIT_SAWTOOTH,
	WAVEFORM_BANDLIMIT_SAWTOOTH_REVERSE,
	WAVEFORM_BANDLIMIT_SQUARE,
	WAVEFORM_BANDLIMIT_PULSE,
};

enum FilterModes {
	FILTERMODE_LOWPASS,
	FILTERMODE_BANDPASS,
	FILTERMODE_HIGHPASS,
	FILTERMODE_OFF,
	FILTERMODE_COUNT_OF_MODES
};
byte FILTERmode=FILTERMODE_LOWPASS;

enum Menus {
	MENU_MAIN,
	MENU_OSC_LIST,
	MENU_OSC1,
	MENU_OSC2,
	MENU_OSC3,
	MENU_FILT,
	MENU_LFO,
	MENU_EG,
	MENU_FEG,
	MENU_SET_CC,
	MENU_PRG,
	MENU_SYS,
	MENU_REVERB
};
// do not create more than 254 menus
byte menu=255;
byte last_menu=255;
byte menu_set_prg;
int menu_osc_number;

//////////////////////////////////////////////////////////////////////
// Global variables
//////////////////////////////////////////////////////////////////////
float   masterVolume   = 0.8;
uint8_t osc1_wf = WAVEFORM_BANDLIMIT_SAWTOOTH;
uint8_t osc2_wf = WAVEFORM_BANDLIMIT_SAWTOOTH;
uint8_t osc3_wf = WAVEFORM_BANDLIMIT_SAWTOOTH;

enum waveform_selections {
	WF_SELECT_SAWTOOTH,
	WF_SELECT_SQUARE,
	WF_SELECT_STOCK_SQUARE,
	WF_SELECT_STOCK_SINE,
	WF_SELECT_COUNT_OF_SELECTS
};
uint8_t osc1_wf_select = WF_SELECT_SAWTOOTH;
uint8_t osc2_wf_select = WF_SELECT_SAWTOOTH;
uint8_t osc3_wf_select = WF_SELECT_SAWTOOTH;
uint8_t disp_osc1_wf_select = 255;
uint8_t disp_osc2_wf_select = 255;
uint8_t disp_osc3_wf_select = 255;

const float DIV127 = (1.0 / 127.0);

bool  shiftOn;
bool  polyOn;
int disp_polyOn=255;
bool  omniOn;
bool  velocityOn;

float oscTune1;
float oscTune2;
float oscTune3;
float oscVol1;
float oscVol2;
float oscVol3;

bool  sustainPressed;
float channelVolume;

float panorama;
float pulseWidth; // 0.05-0.95
float pitchBend;  // -1/+1 oct
float pitchScale;
int		transpose;

float noiseAmt;

float modAmount=0.;
float modWheel=1.;
float modPosition=0.;
float modRange=0.07;
float modStep=0.02;
unsigned long modTime=10;
unsigned long next_modTime=0;
int modDirection=1;

// LFO
float LFO = 0;
float LFOnoshape = 0;
unsigned int LFOspeed = 2000;
float LFOpitch = 1.;
float LFOdepth = 0.5;
float LFOsamplehold = 1.;
enum LFOmodes {
	LFO_MODE_OFF,
	LFO_MODE_UPDOWN,
	LFO_MODE_UP,
	LFO_MODE_DOWN,
	LFO_COUNT_OF_MODES
};
byte LFOmode = LFO_MODE_OFF;
enum LFOshapes {
	LFO_SINE,
	LFO_SQUARE,
	LFO_SAMPLE_HOLD,
	LFO_COUNT_OF_SHAPES
};
byte LFOshape = LFO_SINE;
enum LFOdests {
	LFO_DEST_OFF,
	LFO_DEST_FILTER,
	LFO_DEST_PULSE_WIDTH,
	LFO_DEST_AMPLITUDE,
	LFO_COUNT_OF_DESTS
};
byte LFOdest = LFO_DEST_FILTER;
// reverb
float reverbRoomsize;
float reverbDamping;
float reverbMix;

// filter
float filtFreq; // 20-AUDIO_SAMPLE_RATE_EXACT/2.5
float filtReso; // 0.9-5.0
float filtAtt;  // 0-1
float filtOct;  // 0-7

// envelope
bool  envOn;
float envDelay;   // 0-11880
float envAttack;  // 0-11880
float envHold;    // 0-11880
float envDecay;   // 0-11880
float envSustain; // 0-1
float envRelease; // 0-11880

// envelope2
bool  env2On;
float env2Delay;   // 0-11880
float env2Attack;  // 0-11880
float env2Hold;    // 0-11880
float env2Decay;   // 0-11880
float env2Sustain; // 0-1
float env2Release; // 0-11880

// FX
/*
bool  flangerOn;
int   flangerOffset;
int   flangerDepth;
float flangerFreqCoarse;
float flangerFreqFine;
*/

// portamento
bool     portamentoOn;
uint32_t portamentoTime;
int8_t   portamentoDir;
float    portamentoStep;
float    portamentoPos;

// first init. for some reason, running init_program in setup does not work. moving that to
// the loop function, will run after first loop completes.
bool first_init=true;

int8_t notesOn[NVOICES]      = { -1, -1, -1, -1, -1, -1, -1, -1, };
int8_t notesPressed[NVOICES] = { -1, -1, -1, -1, -1, -1, -1, -1, };
int8_t lastVelocity; // used for retrigger in mono mode of previously-held keys
int8_t notes_pressed_now=0;
int8_t disp_notes_pressed_now=255;

//////////////////////////////////////////////////////////////////////
// forward declaration of functions that have issues with compiling
//////////////////////////////////////////////////////////////////////
void OnControlChange(uint8_t channel, uint8_t control, uint8_t value);
void set_program();
inline void updatePolyMode();
inline void updatePan();
inline float noteToFreq(float note, int useLayer);

//////////////////////////////////////////////////////////////////////
// storage variables and functions
//////////////////////////////////////////////////////////////////////
int patch_number=0;

// define patch variables here. new variables should be put at the end of PROGRAMvars, but before the count
enum PROGRAMvars {
	PRG_OSC1_TUNE,
	PRG_OSC2_TUNE,
	PRG_OSC3_TUNE,
	PRG_OSC1_MIX,
	PRG_OSC2_MIX,
	PRG_OSC3_MIX,
	PRG_OSC1_ARB,
	PRG_OSC2_ARB,
	PRG_OSC3_ARB,
	PRG_PULSE_WIDTH,
	PRG_PORT_SPEED,
	PRG_POLY_MODE,
	PRG_FILT_FREQ,
	PRG_FILT_RES,
	PRG_FILT_OCT,
	PRG_FILT_MODE,
	PRG_LFO_SPEED,
	PRG_LFO_DEPTH,
	PRG_LFO_SHAPE,
	PRG_LFO_MODE,
	PRG_LFO_DEST,
	PRG_ENV_A,
	PRG_ENV_D,
	PRG_ENV_S,
	PRG_ENV_R,
	PRG_FILT_ENV_A,
	PRG_FILT_ENV_D,
	PRG_FILT_ENV_S,
	PRG_FILT_ENV_R,
	PRG_MASTER_VOL,
	PRG_NOISE_AMT,
	PRG_BEND_SCALE,
	PRG_REVERB_ROOMSIZE,
	PRG_REVERB_DAMPING,
	PRG_REVERB_MIX,
	PRG_COUNT_OF_VARS
};

byte CC_PARAM_MAP[255]={};
// map MIDI control channels to parameter control here
// 0-126 = unshift,, 127=255 = shift
// for instance, 21 = unshift, 21+127 = 148  = shifted use of 21
void init_cc_param_map(){
	CC_PARAM_MAP[PRG_OSC1_TUNE]		= 41;
	CC_PARAM_MAP[PRG_OSC2_TUNE]		= 42;
	CC_PARAM_MAP[PRG_OSC3_TUNE]		= 43;
	CC_PARAM_MAP[PRG_OSC1_MIX]		= 45;
	CC_PARAM_MAP[PRG_OSC2_MIX]		= 46;
	CC_PARAM_MAP[PRG_OSC3_MIX]		= 47;
	CC_PARAM_MAP[PRG_PULSE_WIDTH]	= 92;
	CC_PARAM_MAP[PRG_PORT_SPEED]	= 28;
	CC_PARAM_MAP[PRG_POLY_MODE]		= 74;  // was 54 but that got flipped when starting beatstep pro
	CC_PARAM_MAP[PRG_FILT_FREQ]		= 26;
	CC_PARAM_MAP[PRG_FILT_RES]		= 25;
	CC_PARAM_MAP[PRG_FILT_OCT]		= 22;
	CC_PARAM_MAP[PRG_FILT_MODE]		= 58;
	CC_PARAM_MAP[PRG_LFO_SPEED]		= 25;
	CC_PARAM_MAP[PRG_LFO_DEPTH]		= 26;
	CC_PARAM_MAP[PRG_LFO_SHAPE]		= 55;
	CC_PARAM_MAP[PRG_LFO_MODE]		= 56;
	CC_PARAM_MAP[PRG_LFO_DEST]		= 57;
	CC_PARAM_MAP[PRG_ENV_A]				= 148;
	CC_PARAM_MAP[PRG_ENV_D]				= 149;
	CC_PARAM_MAP[PRG_ENV_S]				= 150;
	CC_PARAM_MAP[PRG_ENV_R]				= 151;
	CC_PARAM_MAP[PRG_FILT_ENV_A]	= 152;
	CC_PARAM_MAP[PRG_FILT_ENV_D]	= 153;
	CC_PARAM_MAP[PRG_FILT_ENV_S]	= 154;
	CC_PARAM_MAP[PRG_FILT_ENV_R]	= 155;
	CC_PARAM_MAP[PRG_MASTER_VOL]	= 49;
	CC_PARAM_MAP[PRG_OSC1_ARB]		= 51;
	CC_PARAM_MAP[PRG_OSC2_ARB]		= 52;
	CC_PARAM_MAP[PRG_OSC3_ARB]		= 53;
	CC_PARAM_MAP[PRG_NOISE_AMT]		= 44;
	CC_PARAM_MAP[PRG_BEND_SCALE]	= 27;
	CC_PARAM_MAP[PRG_REVERB_ROOMSIZE]=71;
	CC_PARAM_MAP[PRG_REVERB_DAMPING]=72;
	CC_PARAM_MAP[PRG_REVERB_MIX]=73;
}
/*
void init_cc_param_map(){
	CC_PARAM_MAP[PRG_OSC1_TUNE]		= 41;
	CC_PARAM_MAP[PRG_OSC2_TUNE]		= 42;
	CC_PARAM_MAP[PRG_OSC3_TUNE]		= 43;
	CC_PARAM_MAP[PRG_OSC_MIX1]		= 45;
	CC_PARAM_MAP[PRG_OSC_MIX2]		= 46;
	CC_PARAM_MAP[PRG_OSC_MIX3]		= 47;
	CC_PARAM_MAP[PRG_PULSE_WIDTH]	= 92;
	CC_PARAM_MAP[PRG_PORT_SPEED]	= 28;
	CC_PARAM_MAP[PRG_POLY_MODE]		= 59;
	CC_PARAM_MAP[PRG_FILT_FREQ]		= 24;
	CC_PARAM_MAP[PRG_FILT_RES]		= 23;
	CC_PARAM_MAP[PRG_FILT_OCT]		= 21;
	CC_PARAM_MAP[PRG_FILT_MODE]		= 31;
	CC_PARAM_MAP[PRG_LFO_SPEED]		= 16;
	CC_PARAM_MAP[PRG_LFO_DEPTH]		= 17;
	CC_PARAM_MAP[PRG_LFO_SHAPE]		= 35;
	CC_PARAM_MAP[PRG_LFO_MODE]		= 25;
	CC_PARAM_MAP[PRG_LFO_DEST]		= 26;
	CC_PARAM_MAP[PRG_ENV_A]				= 11;
	CC_PARAM_MAP[PRG_ENV_D]				= 2;
	CC_PARAM_MAP[PRG_ENV_S]				= 12;
	CC_PARAM_MAP[PRG_ENV_R]				= 13;
	CC_PARAM_MAP[PRG_FILT_ENV_A]	= 5;
	CC_PARAM_MAP[PRG_FILT_ENV_D]	= 10;
	CC_PARAM_MAP[PRG_FILT_ENV_S]	= 84;
	CC_PARAM_MAP[PRG_FILT_ENV_R]	= 70;
	CC_PARAM_MAP[PRG_MASTER_VOL]	= 49;
	CC_PARAM_MAP[PRG_OSC1_ARB]		= 51;
	CC_PARAM_MAP[PRG_OSC2_ARB]		= 52;
	CC_PARAM_MAP[PRG_OSC3_ARB]		= 53;
	CC_PARAM_MAP[PRG_NOISE_AMT]		= 44;
}
*/

// setup a key1/2 that will be used to verify whether or not a load from an eeprom 
// slot is probably a patch that was stored by this program
byte PROGRAM_KEY_1=123;
byte PROGRAM_KEY_2=45;
byte ProgramArr[50];
void init_program(){
	//patch_number=-1;
	// initialize a default program
	for (uint8_t i=0; i<PRG_COUNT_OF_VARS; i++) {
		ProgramArr[PRG_OSC1_TUNE]=64;
		ProgramArr[PRG_OSC2_TUNE]=64;
		ProgramArr[PRG_OSC3_TUNE]=64;
		ProgramArr[PRG_OSC1_MIX]=100;
		ProgramArr[PRG_OSC2_MIX]=100;
		ProgramArr[PRG_OSC3_MIX]=100;
		ProgramArr[PRG_PULSE_WIDTH]=64;
		ProgramArr[PRG_PORT_SPEED]=0;
		ProgramArr[PRG_POLY_MODE]=1;
		ProgramArr[PRG_FILT_FREQ]=50;
		ProgramArr[PRG_FILT_RES]=50;
		ProgramArr[PRG_FILT_OCT]=50;
		ProgramArr[PRG_FILT_MODE]=FILTERMODE_LOWPASS;
		ProgramArr[PRG_LFO_MODE]=LFO_MODE_OFF;
		ProgramArr[PRG_LFO_DEST]=LFO_DEST_FILTER;
		ProgramArr[PRG_LFO_SPEED]=64;
		ProgramArr[PRG_LFO_DEPTH]=64;
		ProgramArr[PRG_LFO_SHAPE]=LFO_SINE;
		ProgramArr[PRG_LFO_DEST]=0;
		ProgramArr[PRG_ENV_A]=0;
		ProgramArr[PRG_ENV_D]=0;
		ProgramArr[PRG_ENV_S]=127;
		ProgramArr[PRG_ENV_R]=0;
		ProgramArr[PRG_FILT_ENV_A]=0;
		ProgramArr[PRG_FILT_ENV_D]=0;
		ProgramArr[PRG_FILT_ENV_S]=127;
		ProgramArr[PRG_FILT_ENV_R]=0;
		ProgramArr[PRG_MASTER_VOL]=127;
		ProgramArr[PRG_OSC1_ARB]=0;
		ProgramArr[PRG_OSC2_ARB]=0;
		ProgramArr[PRG_OSC3_ARB]=0;
		ProgramArr[PRG_NOISE_AMT]=0;
		ProgramArr[PRG_BEND_SCALE]=1;
		ProgramArr[PRG_REVERB_ROOMSIZE]=127;
		ProgramArr[PRG_REVERB_DAMPING]=127;
		ProgramArr[PRG_REVERB_MIX]=10;
	}
	set_program();
}

#ifdef USE_TOUCHSCREEN
boolean wastouched = true;
unsigned long next_touched_ms=0;
unsigned long next_touched_waittime=100;
long scaled_x;
long scaled_y;
long touch_x_max=3850;
long touch_x_min=428;
long touch_y_max=3730;
long touch_y_min=231;
// slider
int slider_x=10;
int slider_y=40;
int slider_w=300;
int slider_h=70;
int indicator_w=4; // indicator width
int indicator_m=30; // indicator margin


int nr=0;

void scale_touch(long this_x, long this_y){
	if (this_x>touch_x_max) this_x=touch_x_max;
	else if (this_x<touch_x_min) this_x=touch_x_min;
	if (this_y>touch_y_max) this_y=touch_y_max;
	else if (this_y<touch_y_min) this_y=touch_y_min;
	scaled_x=map(this_x, touch_x_max, touch_x_min, 0, 319);
	scaled_y=map(this_y, touch_y_max, touch_y_min, 0, 239);
}

void showtext(int line_number, String text, boolean clearDisplay){
	// if debugging is enabled then it makes sense to send this new text to the debug window
#if SYNTH_DEBUG > 2
			SYNTH_SERIAL.println(text);
#endif
	if (clearDisplay) {
  	tft.fillScreen(ILI9341_BLACK);
		tft.drawRect(0, 0, 128, 64, ILI9341_RED);

		tft.drawRect(0, 0, 128, 22, ILI9341_RED);
		tft.drawRect(0, 21,128, 22, ILI9341_RED);
		tft.drawRect(0, 42,128, 23, ILI9341_RED);
		//tft.drawRect(0, 42,128, 11, ILI9341_RED);
		//tft.drawRect(0, 52,128, 12, ILI9341_RED);
	}

	int tx=2, ty=0;
	int ry=0;
	int rh=21;
	if (line_number==1){
    tft.setFont(Arial_12);
		ty=15;
		ry=1;
		rh=40;
	} else if (line_number==2){
    tft.setFont(Arial_12);
		ty=57;
		ry=42;
		rh=40;
	} else if (line_number==3){
    tft.setFont(Arial_12);
		ty=91;
		ry=83;
		rh=29;
	} else if (line_number==4){
    tft.setFont(Arial_12);
		ty=121;
		ry=113;
		rh=30;
	} else {
		// just do two lines, but 3 would be y=52 if needed in the future
		return;
	}
	tft.fillRect(1, ry, 126, rh, ILI9341_RED);
	tft.setTextColor(ILI9341_WHITE);
	tft.setCursor(tx, ty);
	tft.print(text);
	//tft.display();
}

void menu_drawbutton(int bsize, int bx, int by, int bw, int bh, int tx, int ty, long int bbgcol, long int bfgcol, long int btcol, String t1, String t2=""){
	if (bsize==3){
		tft.drawRect(bx, by, bw, bh, bbgcol);
		tft.fillRect(bx+1, by+1, bw-2, bh-2, bfgcol);
		tft.setFont(Arial_24_Bold);
		tft.setTextColor(btcol);
		tft.setCursor(tx, ty);
		tft.print(t1);
		if (t2!=""){
			tft.setFont(Arial_12_Bold);
			tft.setCursor(tx, ty+30);
			tft.print(t2);
		}
	}
}

void menu_banner(String t){
	// header
	tft.drawRect(0, 0, 200, 32, ILI9341_YELLOW);
	tft.fillRect(1, 1, 198, 30, ILI9341_BLACK);
	tft.setFont(Arial_24_Bold);
	tft.setTextColor(ILI9341_RED);
	tft.setCursor(3, 3);
	tft.print(t);

	// static home button
	tft.drawRect(200, 0, 120, 32, ILI9341_YELLOW);
	tft.fillRect(201, 1, 118, 30, 0XBDF7);
	tft.setFont(Arial_24_Bold);
	tft.setTextColor(ILI9341_RED);
	tft.setCursor(208, 3);
	tft.print("HOME");
}

void menu_main(){
	menu_banner("MAIN MENU");

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "OSC");
	menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FILT");
	menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "LFO");
	menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "EG");
	menu_drawbutton(3, 100, 114, 100, 80, 105, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "PRG");
	menu_drawbutton(3, 200, 114, 100, 80, 205, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SYS");
}

void menu_reverb(){
	menu_banner("REVERB");

	menu_drawbutton(3, 0, 34, 100, 80, 10, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SIZE");
	menu_drawbutton(3, 100, 34, 100, 80, 102, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "DAMP");
	menu_drawbutton(3, 200, 34, 100, 80, 214, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "MIX");
}

void menu_filt(){
	menu_banner("FILTER");

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FREQ", (String)filtFreq);
	menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "RES", (String)filtReso);
	menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "OCT", (String)filtOct);
	menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "MOD", (String)FILTERmode);
}

void menu_lfo(){
	menu_banner("LFO");

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SPD", (String)LFOspeed);
	menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "DEP", (String)LFOdepth);
	menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SHAP", (String)LFOshape);
	menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "MOD", (String)LFOmode);
	menu_drawbutton(3, 100, 114, 100, 80, 105, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "DEST", (String)LFOdest);
}

void menu_eg(){
	menu_banner("ENV GEN");

	menu_drawbutton(3, 0, 34, 80, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "A");
	menu_drawbutton(3, 80, 34, 80, 80, 85, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "D");
	menu_drawbutton(3, 160, 34, 80, 80, 165, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "S");
	menu_drawbutton(3, 240, 34, 80, 80, 245, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "R");
	menu_drawbutton(3, 0, 114, 80, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FA");
	menu_drawbutton(3, 80, 114, 80, 80, 85, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FD");
	menu_drawbutton(3, 160, 114, 80, 80, 165, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FS");
	menu_drawbutton(3, 240, 114, 80, 80, 245, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FR");
}

void menu_prg(){
	menu_banner("PROGRAMS");

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "PREV");
	menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "NEXT");
	menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "LOAD");
	menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SAVE");
	menu_drawbutton(3, 100, 114, 100, 80, 105, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "INIT");
}

void menu_sys(){
	menu_banner("SYSTEM");

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "BEND");
	menu_drawbutton(3, 100, 34, 100, 80, 115, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "REV");
}

void menu_osc_list(){
	menu_banner("OSC");

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "OSC1");
	menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "OSC2");
	menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "OSC3");
	menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "M/P");
	menu_drawbutton(3, 100, 114, 100, 80, 105, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "PORT");
	menu_drawbutton(3, 200, 114, 100, 80, 205, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "NOIS");
}

void menu_osc(int this_osc){
	menu_banner((String)"OSC "+this_osc);

	menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "WAV");
	menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "TUNE");
	menu_drawbutton(3, 200, 34, 120, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "VOL");

	menu_drawbutton(3, 200, 114, 120, 80, 205, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "BACK");
}

void menu_draw_slider(long this_value){
	// frame
	tft.drawRect(slider_x-1, slider_y-1, slider_w+2, slider_h+2, ILI9341_YELLOW);
	tft.fillRect(slider_x, slider_y, slider_w, slider_h, ILI9341_WHITE);
	// middle line
	tft.fillRect(slider_x, slider_y+(slider_h/2)-2, slider_w, 4, ILI9341_RED);
	// position indicator
	long this_pos=map(1.*this_value/127, 0., 1., slider_x+indicator_m, slider_x+slider_w-indicator_m);
	tft.fillRect(this_pos-(indicator_w/2), slider_y+2, indicator_w, slider_h-4, ILI9341_RED);
}

void menu_set_cc(){
	int this_menu_set_cc=CC_PARAM_MAP[menu_set_prg];
	int this_menu_set_cc_value=ProgramArr[menu_set_prg];
	menu_banner((String)"CC " + this_menu_set_cc);

	// back button
	menu_drawbutton(3, 200, 114, 100, 80, 205, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "BACK");

	//long this_pos=map(1.*this_menu_set_cc_value/127, 0., 1., slider_x+indicator_m, slider_x+slider_w-indicator_m);
	menu_draw_slider(this_menu_set_cc_value);
}

void goto_menu(byte this_menu){
	if (menu!=this_menu){
		last_menu=menu;
		menu=this_menu;

		// going to a new menu, clear menu area
		tft.fillRect(0, 0, 320, 207, ILI9341_BLACK);

		if (this_menu==MENU_MAIN){
			menu_main();
		} else if (this_menu==MENU_OSC_LIST){
			menu_osc_list();
		} else if (this_menu==MENU_OSC1){
			menu_osc(1);
		} else if (this_menu==MENU_OSC2){
			menu_osc(2);
		} else if (this_menu==MENU_OSC3){
			menu_osc(3);
		} else if (this_menu==MENU_EG){
			menu_eg();
		} else if (this_menu==MENU_LFO){
			menu_lfo();
		} else if (this_menu==MENU_SYS){
			menu_sys();
		} else if (this_menu==MENU_REVERB){
			menu_reverb();
		} else if (this_menu==MENU_FILT){
			menu_filt();
		} else if (this_menu==MENU_PRG){
			menu_prg();
		} else if (this_menu==MENU_SET_CC){
			menu_set_cc();
		}
	}
}

void menu_slider(long this_x, long this_y){
	if (this_x>touch_x_max) this_x=touch_x_max;
	else if (this_x<touch_x_min) this_x=touch_x_min;
	if (this_y>touch_y_max) this_y=touch_y_max;
	else if (this_y<touch_y_min) this_y=touch_y_min;
	scaled_x=map(this_x, touch_x_max, touch_x_min, 0, 319);
	scaled_y=map(this_y, touch_y_max, touch_y_min, 0, 239);

	if (scaled_x>=slider_x && scaled_y<slider_x+slider_w &&
			scaled_y>=slider_y && scaled_y<slider_y+slider_h){
		// dragging inside slider area
		int new_cc_val=map(scaled_x, slider_x, slider_x+slider_w, 0, 127);
		if (new_cc_val<0) new_cc_val=0;
		if (new_cc_val>127) new_cc_val=127;
		ProgramArr[menu_set_prg]=new_cc_val;
		OnControlChange(99, CC_PARAM_MAP[menu_set_prg], ProgramArr[menu_set_prg]);
		menu_draw_slider(new_cc_val);
	}
}

void menu_touch(unsigned int tx, unsigned int ty){
	bool this_shiftOn=shiftOn;
	if (tx>=200 && tx<320 && ty>=0 && ty<32){
		// static home button
		goto_menu(MENU_MAIN);
	} else if (menu==MENU_MAIN){
		if (tx>=0 && tx<80 && ty>=34 && ty<114){
			// pressed OSC_LIST button
			goto_menu(MENU_OSC_LIST);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			// FILT
			goto_menu(MENU_FILT);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			// LFO
			goto_menu(MENU_LFO);
		} else if (tx>=0 && tx<100 && ty>=114 && ty<(114+80)){
			// EG
			goto_menu(MENU_EG);
		} else if (tx>=100 && tx<200 && ty>=114 && ty<(114+80)){
			// PRG
			goto_menu(MENU_PRG);
		} else if (tx>=200 && tx<300 && ty>=114 && ty<(114+80)){
			// SYS
			goto_menu(MENU_SYS);
		}
	} else if (menu==MENU_REVERB){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_REVERB_ROOMSIZE;
			goto_menu(MENU_SET_CC);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_REVERB_DAMPING;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_REVERB_MIX;
			goto_menu(MENU_SET_CC);
		}
	} else if (menu==MENU_FILT){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_FILT_FREQ;
			goto_menu(MENU_SET_CC);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_FILT_RES;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_FILT_OCT;
			goto_menu(MENU_SET_CC);
		} else if (tx>=0 && tx<100 && ty>=114 && ty<(114+80)){
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_FILT_MODE], 127);
			shiftOn=this_shiftOn;
		}
	} else if (menu==MENU_LFO){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_LFO_SPEED;
			goto_menu(MENU_SET_CC);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_LFO_DEPTH;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_LFO_SHAPE], 127);
			shiftOn=this_shiftOn;
		} else if (tx>=0 && tx<100 && ty>=114 && ty<(114+80)){
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_LFO_MODE], 127);
			shiftOn=this_shiftOn;
		} else if (tx>=100 && tx<200 && ty>=114 && ty<(114+80)){
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_LFO_DEST], 127);
			shiftOn=this_shiftOn;
		}
	} else if (menu==MENU_EG){
		if (tx>=0 && tx<80 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_ENV_A;
			goto_menu(MENU_SET_CC);
		} else if (tx>=80 && tx<160 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_ENV_D;
			goto_menu(MENU_SET_CC);
		} else if (tx>=160 && tx<240 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_ENV_S;
			goto_menu(MENU_SET_CC);
		} else if (tx>=240 && tx<320 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_ENV_R;
			goto_menu(MENU_SET_CC);
		} else if (tx>=0 && tx<80 && ty>=114 && ty<(114+80)){
			menu_set_prg=PRG_FILT_ENV_A;
			goto_menu(MENU_SET_CC);
		} else if (tx>=80 && tx<160 && ty>=114 && ty<(114+80)){
			menu_set_prg=PRG_FILT_ENV_D;
			goto_menu(MENU_SET_CC);
		} else if (tx>=160 && tx<240 && ty>=114 && ty<(114+80)){
			menu_set_prg=PRG_FILT_ENV_S;
			goto_menu(MENU_SET_CC);
		} else if (tx>=240 && tx<320 && ty>=114 && ty<(114+80)){
			menu_set_prg=PRG_FILT_ENV_R;
			goto_menu(MENU_SET_CC);
		}
	} else if (menu==MENU_OSC1){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			// WAVE button
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_OSC1_ARB], 127);
			shiftOn=this_shiftOn;
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			// TUN button
			menu_set_prg=PRG_OSC1_TUNE;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			// VOL button
			menu_set_prg=PRG_OSC1_MIX;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=114 && ty<(114+80)){
			// pressed back button
			goto_menu(MENU_OSC_LIST);
		}
	} else if (menu==MENU_OSC2){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			// WAVE button
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_OSC2_ARB], 127);
			shiftOn=this_shiftOn;
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			// TUN button
			menu_set_prg=PRG_OSC2_TUNE;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			// VOL button
			menu_set_prg=PRG_OSC2_MIX;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=114 && ty<(114+80)){
			// pressed back button
			goto_menu(MENU_OSC_LIST);
		}
	} else if (menu==MENU_OSC3){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			// WAVE button
			shiftOn=false;
			OnControlChange(SYNTH_MIDICHANNEL, CC_PARAM_MAP[PRG_OSC3_ARB], 127);
			shiftOn=this_shiftOn;
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			// TUN button
			menu_set_prg=PRG_OSC3_TUNE;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			// VOL button
			menu_set_prg=PRG_OSC3_MIX;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=114 && ty<(114+80)){
			// pressed back button
			goto_menu(MENU_OSC_LIST);
		}
	} else if (menu==MENU_OSC_LIST){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			goto_menu(MENU_OSC1);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			goto_menu(MENU_OSC2);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			goto_menu(MENU_OSC3);
		} else if (tx>=0 && tx<100 && ty>=114 && ty<(114+80)){
			// pressed mono/poly button
			if (polyOn){
				polyOn=false;
				portamentoOn=true;
			} else {
				polyOn=true;
				portamentoOn=false;
			}
			updatePolyMode();
		} else if (tx>=100 && tx<200 && ty>=114 && ty<(114+80)){
			// pressed portamento
			menu_set_prg=PRG_PORT_SPEED;
			goto_menu(MENU_SET_CC);
		} else if (tx>=200 && tx<300 && ty>=114 && ty<(114+80)){
			menu_set_prg=PRG_NOISE_AMT;
			goto_menu(MENU_SET_CC);
		}
	} else if (menu==MENU_PRG){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			// previous
			OnControlChange(SYNTH_MIDICHANNEL, 112, 127);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			// next
			OnControlChange(SYNTH_MIDICHANNEL, 113, 127);
		} else if (tx>=200 && tx<300 && ty>=34 && ty<(34+80)){
			// load
			OnControlChange(SYNTH_MIDICHANNEL, 115, 127);
		} else if (tx>=0 && tx<100 && ty>=114 && ty<(114+80)){
			// save
			OnControlChange(SYNTH_MIDICHANNEL, 117, 127);
		} else if (tx>=100 && tx<200 && ty>=114 && ty<(114+80)){
			// init
			OnControlChange(SYNTH_MIDICHANNEL, 114, 127);
		}
	} else if (menu==MENU_SYS){
		if (tx>=0 && tx<100 && ty>=34 && ty<(34+80)){
			menu_set_prg=PRG_BEND_SCALE;
			goto_menu(MENU_SET_CC);
		} else if (tx>=100 && tx<200 && ty>=34 && ty<(34+80)){
			goto_menu(MENU_REVERB);
		}
	} else if (menu==MENU_SET_CC){
		if (tx>=200 && tx<300 && ty>=114 && ty<(114+80)){
			// pressed back button
			goto_menu(last_menu);
		}
	}
}
#endif

void save_program(){
	if (patch_number>=0 && patch_number<50){
		if (sdcard_enabled){
			// build filename
			char filename[]="PATCH_00.TXT";
			filename[6]=patch_number/10+'0';
			filename[7]=patch_number%10+'0';

			// remove previous settings file
			SD.remove(filename);
			// create and write to file
			myFile=SD.open(filename, FILE_WRITE);
			if (myFile){
				for (int i=0;i<50;i++){
					myFile.println((String)i + "=" + ProgramArr[i]);
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.println((String)"parameter " + i + "=" + ProgramArr[i]);
#endif
				}
				myFile.close();
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.println((String)"patch_number " + patch_number + "saved to sdcard as " + filename);
#endif
			} else {
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.println((String)"could not create filename: " + filename);
#endif
			}
		}

#ifdef USE_TOUCHSCREEN
		text=(String)"Saved";
		// showtext(2, text, false);
#endif
	} else {
#if SYNTH_DEBUG > 0
		SYNTH_SERIAL.print("save_program: cannot save, invalid patch_number: ");
		SYNTH_SERIAL.println(patch_number);
#endif
	}
}

void load_program(){
	if (patch_number>=0 && patch_number<50){
		char filename[]="PATCH_00.TXT";
		filename[6]=patch_number/10+'0';
		filename[7]=patch_number%10+'0';
#if SYNTH_DEBUG > 0
			Serial.println((String)"using filename " + filename);
#endif
		if (SD.exists(filename)){
#if SYNTH_DEBUG > 0
			Serial.println((String)"reading file");
#endif
			char b;
			String line="";
			String sValue="";
			String sKey="";
			int sPart=0;
			int iKey;
			int iVal;
			myFile = SD.open(filename);
			while (myFile.available()){
				b=myFile.read();
				if (String(b)=="="){
					sPart=1;
				} else if (String(b)=="\n"){
					// end of line
					iKey=sKey.toInt();
					iVal=sValue.toInt();
					if (iKey>=0 && iKey<50 && iVal>=0 && iVal<=256){
#if SYNTH_DEBUG > 0
					Serial.println((String)" found: " + iKey+ " = " + iVal);
#endif
						ProgramArr[iKey]=iVal;
					}
					sValue="";
					sKey="";
					sPart=0;
				} else {
					if (sPart==0){
						sKey+=b;
					} else {
						sValue+=b;
					}
				}
			}
			myFile.close();
		} else {
#if SYNTH_DEBUG > 0
			Serial.println((String)"filename " + filename+ " not found");
#endif
		}
		set_program();

#if SYNTH_DEBUG > 0
		SYNTH_SERIAL.println((String)"patch_number " + patch_number + " loaded from " + filename);
#endif
	} else {
#if SYNTH_DEBUG > 0
		SYNTH_SERIAL.print("load_program: cannot load, invalid patch_number: ");
		SYNTH_SERIAL.println(patch_number);
#endif
	}
}

void set_program(){
	// loop through each CC_PARAM_MAP and send the patch value for that variable for a CC change
	for (uint8_t i=0; i<PRG_COUNT_OF_VARS; i++) {
		if (CC_PARAM_MAP[i]>0){
			// send MIDI channel=99 to tell the OnControlChange program that for latching values you just want to 
			// use whatever value is sent in, not expect 127 to cycle through values
			OnControlChange(99, CC_PARAM_MAP[i], ProgramArr[i]);
		}
	}

#ifdef USE_TOUCHSCREEN
	if (patch_number<0){
		//text=(String)"Init Preset";
		patch_display="init";
	} else {
		//text=(String)"Preset " + patch_number;
		patch_display=(String)"P=" + patch_number;
	}
	// showtext(1, text, false);
	//text=(String)"Loaded";
	// showtext(2, text, false);
#endif
}

inline void notesReset(int8_t* notes) {
	memset(notes,-1,NVOICES*sizeof(int8_t));
	notes_pressed_now=0;
}

inline void notesAdd(int8_t* notes, uint8_t note, uint8_t velocity) {
	int8_t *end=notes+NVOICES;
	int8_t noteNumber=0;
	do {
		if(*notes == -1) {
			*notes = note;
			lastVelocity=velocity;
			break;
		}
		noteNumber++;
	} while (++notes < end);
}

inline int8_t notesDel(int8_t* notes, uint8_t note) {
	int8_t lastNote = -1;
	int8_t *pos=notes, *end=notes+NVOICES;
	while (++pos < end && *(pos-1) != note);
	if (pos-1 != notes) lastNote = *(pos-2);
	while (pos < end) {
		*(pos-1) = *pos;
		if (*pos++ == -1) break;
	}
	if (*(end-1)==note || pos == end)
			*(end-1) = -1;
	return lastNote;
}

inline bool notesFind(int8_t* notes, uint8_t note) {
	int8_t *end=notes+NVOICES;
	do {
		if (*notes == note) return true;
	} while (++notes < end);
	return false;
}

//////////////////////////////////////////////////////////////////////
// Parameter control functions
//////////////////////////////////////////////////////////////////////
inline void updateReverb() {
	reverb1.roomsize(reverbRoomsize);
	reverb1.damping(reverbDamping);

	mixerL2.gain(0, 1.0-reverbMix);
	mixerL2.gain(1, reverbMix);
}

inline void updateFilterMode() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		// enable mixer input that corresponds to the lfo type, expects 3=unfiltered
		for (uint8_t fm=0; fm<FILTERMODE_COUNT_OF_MODES; ++fm) {
			if (fm == FILTERmode) o->mix->gain(fm,filtAtt);
			else                  o->mix->gain(fm,0);
		}
	} while (++o < end);
}

inline void updateFilter() {
	float this_filtFreq=filtFreq;
	if (LFOdest==LFO_DEST_FILTER){
		this_filtFreq=filtFreq*LFO*LFOsamplehold;
	}
	if (this_filtFreq>17000) this_filtFreq=17000;
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		o->filt->octaveControl(filtOct);
		o->filt->frequency(this_filtFreq);
		o->filt->resonance(filtReso);
	} while (++o < end);
}

inline void updatePulseWidth() {
	float this_pulseWidth=pulseWidth;
	if (LFOdest==LFO_DEST_PULSE_WIDTH){
		this_pulseWidth=pulseWidth*LFO*LFOsamplehold;
	}
	if (osc1_wf==WAVEFORM_BANDLIMIT_PULSE){
		Oscillator *o=oscs,*end=oscs+NVOICES;
		do {
			if (o->note < 0) continue;
			o->wf1->pulseWidth(this_pulseWidth);
		} while(++o < end);
	}
	if (osc2_wf==WAVEFORM_BANDLIMIT_PULSE){
		Oscillator *o=oscs,*end=oscs+NVOICES;
		do {
			if (o->note < 0) continue;
			o->wf2->pulseWidth(this_pulseWidth);
		} while(++o < end);
	}
	if (osc3_wf==WAVEFORM_BANDLIMIT_PULSE){
		Oscillator *o=oscs,*end=oscs+NVOICES;
		do {
			if (o->note < 0) continue;
			o->wf3->pulseWidth(this_pulseWidth);
		} while(++o < end);
	}
	return;
}

inline void updateVolume() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	float velocity;
	do {
		if (o->note < 0) continue;
		velocity = velocityOn ? o->velocity/127. : 1;
		float this_volume=velocity*channelVolume*GAIN_OSC;
		if (LFOdest==LFO_DEST_AMPLITUDE){
			this_volume=this_volume*LFO*LFOsamplehold;
		}
		o->wf1->amplitude(this_volume*oscVol1);
		o->wf2->amplitude(this_volume*oscVol2);
		o->wf3->amplitude(this_volume*oscVol3);
	} while(++o < end);
}

inline void updateEnvelope() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		o->env->delay(envDelay);
		o->env->attack(envAttack);
		o->env->hold(envHold);
		o->env->decay(envDecay);
		o->env->sustain(envSustain);
		o->env->release(envRelease);
	} while (++o < end);
}

inline void updateEnvelope2() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		o->env2->delay(env2Delay);
		o->env2->attack(env2Attack);
		o->env2->hold(env2Hold);
		o->env2->decay(env2Decay);
		o->env2->sustain(env2Sustain);
		o->env2->release(env2Release);
	} while (++o < end);
}

inline void updateEnvelopeMode() {
	float env    = envOn ? 1 : 0;
	float noenv  = envOn ? 0 : 1;
	for (uint8_t i=0; i<2; ++i) {
		// env
		envmixer1.gain(i,env);
		envmixer2.gain(i,env);
		envmixer3.gain(i,env);
		envmixer4.gain(i,env);
		// no env
		envmixer1.gain(i+2,noenv);
		envmixer2.gain(i+2,noenv);
		envmixer3.gain(i+2,noenv);
		envmixer4.gain(i+2,noenv);
	}
}

void LFOupdate(bool retrig){
	if (LFOmode==LFO_MODE_OFF) {
		LFO=1.;
		LFOdepth=1.;
		return;
	}
  static unsigned long LFOtime = 0;
  static bool LFOdirection = false;
  unsigned long currentMicros = micros();

  if (retrig == true) {
		if (LFOmode==LFO_MODE_UP){
			// start
			// UP really means go 0->1, 0->1...
			LFO=0.;
			LFOdirection=false;
		} else {
			// everything other than UP really means go 1->0->1->0...
			LFO=1.;
			LFOdirection=true;
		}
		LFOnoshape=LFO;
	}

  if (currentMicros - LFOtime >= LFOspeed || retrig==true) {
    LFOtime = currentMicros;

		// generate new random depth for sample&hold
		bool gen_rand_depth=false;

    // Update LFO
    if (LFOdirection == false) {
			// going up
      LFOnoshape = (LFOnoshape + 0.01);
      if (LFOnoshape >= 1.) {
				// top reached
				if (LFOshape==LFO_SAMPLE_HOLD){
					gen_rand_depth=true;
				}
				
				if (LFOmode==LFO_MODE_UP){
					// UP really means go 0->1, 0->1
					LFOdirection = false;
					LFOnoshape=0.;
				} else {
					LFOdirection = true;
					LFOnoshape=1.;
				}
      }
    } else {
			// going down
      LFOnoshape = (LFOnoshape - 0.01);
      if (LFOnoshape <= 0) {
				// bottom reached
				if (LFOshape==LFO_SAMPLE_HOLD){
					gen_rand_depth=true;
				}
				if (LFOmode==LFO_MODE_DOWN){
        	LFOdirection = true;
					LFOnoshape=1.;
				} else {
        	LFOdirection = false;
					LFOnoshape=0.;
				}
      }
    }

		if (LFOshape==LFO_SAMPLE_HOLD){
			if (gen_rand_depth){
				// generate a random depth for sample&hold
				long randDepth=random(127);
				LFOsamplehold = 1. - (LFOdepth * (1. * randDepth)/127.);
			}
		} else {
			LFOsamplehold = 1.;
		}

		if (LFOshape==LFO_SAMPLE_HOLD){
			// always keep LFO on for sample&hold, the LFOsamplehold will be what changes
			LFO=1.;
		} else if (LFOshape==LFO_SQUARE){
			if (LFOnoshape>=0.5){
				LFO=1.;
			} else {
				LFO=0.;
			}
		} else {
			LFO=1. - (LFOdepth + (LFOnoshape * (1. - LFOnoshape)));
		}

		if (LFOdest==LFO_DEST_FILTER){
			updateFilter();
		} else if (LFOdest==LFO_DEST_PULSE_WIDTH){
			updatePulseWidth();
		} else if (LFOdest==LFO_DEST_AMPLITUDE){
			updateVolume();
		}
  }
}

/*
void updateFlanger() {
	if (flangerOn) {
		AudioNoInterrupts();
		flangerL.voices(flangerOffset,flangerDepth,flangerFreqCoarse+flangerFreqFine);
		flangerR.voices(flangerOffset,flangerDepth,flangerFreqCoarse+flangerFreqFine);
		AudioInterrupts();
	} else {
		flangerL.voices(FLANGE_DELAY_PASSTHRU,0,0);
		flangerR.voices(FLANGE_DELAY_PASSTHRU,0,0);        
	}
}
*/

void resetAll() {
	shiftOn		 = false;
	polyOn     = true;
	omniOn     = false;
	velocityOn = true;

	oscTune1 = 1./127.;
	oscTune2 = 1./127.;
	oscTune3 = 1./127.;
	oscVol1	 = 1.;
	oscVol2	 = 1.;
	oscVol3	 = 1.;

	FILTERmode	 	 = FILTERMODE_LOWPASS;
	sustainPressed = false;
	channelVolume  = 1.0;
	noiseAmt			 = 0.0;
	panorama       = 0.5;
	pulseWidth     = 0.5;
	pitchBend      = 0;
	pitchScale     = 1;
	transpose			 = 0; 

	// filter
	filtFreq = 17000.;
	filtReso = 1.11;
	filtAtt  = 1.;
	filtOct  = 2.5;

	// envelope
	envOn      = true;
	envDelay   = 0;
	envAttack  = 0;
	envHold    = 0;
	envDecay   = 0;
	envSustain = 1;
	envRelease = 0;

	// noise
	noise1.amplitude(0.0);
	noise2.amplitude(0.0);
	noise3.amplitude(0.0);
	noise4.amplitude(0.0);
	noise5.amplitude(0.0);
	noise6.amplitude(0.0);
	noise7.amplitude(0.0);
	noise8.amplitude(0.0);

	// dc, used for filter envelope
	dc1.amplitude(1);
	dc2.amplitude(1);
	dc3.amplitude(1);
	dc4.amplitude(1);
	dc5.amplitude(1);
	dc6.amplitude(1);
	dc7.amplitude(1);
	dc8.amplitude(1);

	// filter envelope 
	env2On      = true;
	env2Delay   = 0;
	env2Attack  = 0;
	env2Hold    = 0;
	env2Decay   = 0;
	env2Sustain = 1;
	env2Release = 0;

	/*
	// FX
	flangerOn         = false;
	flangerOffset     = DELAY_LENGTH/4;
	flangerDepth      = DELAY_LENGTH/16;
	flangerFreqCoarse = 0;
	flangerFreqFine   = .5;
	*/

	// portamento
	portamentoOn   = false;
	portamentoTime = 1000;
	portamentoDir  = 0;
	portamentoStep = 0;
	portamentoPos  = -1;

	updatePolyMode();
	updateFilterMode();
	updateEnvelope();
	updateEnvelope2();
	updatePan();
}

inline void updateWaveform() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		if (osc1_wf==WAVEFORM_BANDLIMIT_PULSE) o->wf1->pulseWidth(pulseWidth);
		if (osc2_wf==WAVEFORM_BANDLIMIT_PULSE) o->wf2->pulseWidth(pulseWidth);
		if (osc3_wf==WAVEFORM_BANDLIMIT_PULSE) o->wf3->pulseWidth(pulseWidth);
		o->wf1->begin(waveforms[osc1_wf]);
		o->wf2->begin(waveforms[osc2_wf]);
		o->wf3->begin(waveforms[osc3_wf]);
	} while(++o < end);
}

inline void updatePitch() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		if (o->note < 0) continue;
		/*
		if(osc1_wf_select==WF_SELECT_SAWTOOTH){
			o->wf1->arbitraryWaveform(sawTable[o->note], 172);
		} else if(osc1_wf_select==WF_SELECT_SQUARE){
			o->wf1->arbitraryWaveform(squareTable[o->note], 172);
		}
		if(osc2_wf_select==WF_SELECT_SAWTOOTH){
			o->wf2->arbitraryWaveform(sawTable[o->note], 172);
		} else if(osc2_wf_select==WF_SELECT_SQUARE){
			o->wf2->arbitraryWaveform(squareTable[o->note], 172);
		}
		if(osc3_wf_select==WF_SELECT_SAWTOOTH){
			o->wf3->arbitraryWaveform(sawTable[o->note], 172);
		} else if(osc3_wf_select==WF_SELECT_SQUARE){
			o->wf3->arbitraryWaveform(squareTable[o->note], 172);
		}
		*/
		o->wf1->frequency(noteToFreq(o->note, 1));
		o->wf2->frequency(noteToFreq(o->note, 2));
		o->wf3->frequency(noteToFreq(o->note, 3));
	} while(++o < end);
}

inline void updateLayer() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		if (o->note < 0) continue;
		/*
		if(osc1_wf_select==WF_SELECT_SAWTOOTH){
			o->wf1->arbitraryWaveform(sawTable[o->note], 172);
		} else if(osc1_wf_select==WF_SELECT_SQUARE){
			o->wf1->arbitraryWaveform(squareTable[o->note], 172);
		}
		if(osc2_wf_select==WF_SELECT_SAWTOOTH){
			o->wf2->arbitraryWaveform(sawTable[o->note], 172);
		} else if(osc2_wf_select==WF_SELECT_SQUARE){
			o->wf2->arbitraryWaveform(squareTable[o->note], 172);
		}
		if(osc3_wf_select==WF_SELECT_SAWTOOTH){
			o->wf3->arbitraryWaveform(sawTable[o->note], 172);
		} else if(osc3_wf_select==WF_SELECT_SQUARE){
			o->wf3->arbitraryWaveform(squareTable[o->note], 172);
		}
		*/
		o->wf1->frequency(noteToFreq(o->note, 1));
		o->wf2->frequency(noteToFreq(o->note, 2));
		o->wf3->frequency(noteToFreq(o->note, 3));
	} while(++o < end);
}

inline void updateNoiseAmt() {
	noise1.amplitude(noiseAmt);
	noise2.amplitude(noiseAmt);
	noise3.amplitude(noiseAmt);
	noise4.amplitude(noiseAmt);
	noise5.amplitude(noiseAmt);
	noise6.amplitude(noiseAmt);
	noise7.amplitude(noiseAmt);
	noise8.amplitude(noiseAmt);
}

inline void updatePan() {
	float norm  = (polyOn && !portamentoOn) ? GAIN_POLY : GAIN_MONO;
	float left=norm, right=norm;
	if (panorama < 0.5) right *= 2*panorama;
	else left *= 2*(1-panorama);

	for (uint8_t i=0; i<4; ++i) {
		mixerL.gain(i,left);
		mixerR.gain(i,right);
	}
}

inline void updateMasterVolume() {
	// read the volume knob
#ifdef VOLUMEPIN
	float vol = (float) analogRead(VOLUMEPIN) / 1440.0;
#endif
#if AUDIO_BOARD_TYPE==0
	amp1.gain(vol);
	amp2.gain(vol);
#endif

}

inline void oscOff(Oscillator& osc) {
	if (envOn) {
		osc.env->noteOff();
	} else {
		osc.wf1->amplitude(0);
		osc.wf2->amplitude(0);
		osc.wf3->amplitude(0);
	}
	if (env2On) osc.env2->noteOff();
	notesDel(notesOn,osc.note);
	osc.note = -1;
	osc.velocity = 0;
	notes_pressed_now--;
}

inline void allOff() {
	Oscillator *o=oscs,*end=oscs+NVOICES;
	do {
		oscOff(*o);
		o->wf1->amplitude(0);
		o->wf2->amplitude(0);
		o->wf3->amplitude(0);
		o->env->noteOff();
		o->env2->noteOff();
	} while(++o < end);
	notesReset(notesOn);
}

inline void updatePolyMode() {
	if (polyOn){
		ProgramArr[PRG_POLY_MODE]=1;
	} else {
		ProgramArr[PRG_POLY_MODE]=0;
	}
	allOff();
	updateEnvelopeMode();
	updatePan();
}

inline void updatePortamento() {
	if (portamentoDir == 0) return;
	if (oscs->note < 0) {
		portamentoDir = 0;
		return;
	}
	if (portamentoDir < 0) {
		portamentoPos -= portamentoStep;
		if (portamentoPos < oscs->note) {
			portamentoPos = oscs->note;
			portamentoDir = 0;
		}
	} else {
		portamentoPos += portamentoStep;
		if (portamentoPos > oscs->note) {
			portamentoPos = oscs->note;
			portamentoDir = 0;
		}
	}
	oscs->wf1->frequency(noteToFreq(portamentoPos, 1));
	oscs->wf2->frequency(noteToFreq(portamentoPos, 2));
	oscs->wf3->frequency(noteToFreq(portamentoPos, 3));
}

//////////////////////////////////////////////////////////////////////
// Oscillator control functions
//////////////////////////////////////////////////////////////////////
inline float noteToFreq(float note, int useLayer) {
	note=note+transpose;
	// Sets all notes as an offset of A4 (#69)
	if (portamentoOn) note = portamentoPos;
	float thisFreq=SYNTH_TUNING*pow(2,(note - 69)/12.+pitchBend/pitchScale);
	if (useLayer==1){
		if (oscTune1>0.55){
			thisFreq=thisFreq*(map(oscTune1, 0.55, 1.0, 1.0, 2.0));
		} else if (oscTune1<0.45){
			thisFreq=thisFreq*(map(oscTune1, 0.45, 0.0, 1.0, 0.5));
		} else {
			// do not adjust, give room in middle for zero
		}
	} else if (useLayer==2){
		if (oscTune2>0.55){
			thisFreq=thisFreq*(map(oscTune2, 0.55, 1.0, 1.0, 2.0));
		} else if (oscTune2<0.45){
			thisFreq=thisFreq*(map(oscTune2, 0.45, 0.0, 1.0, 0.5));
		} else {
			// do not adjust, give room in middle for zero
		}
	} else if (useLayer==3){
		if (oscTune3>0.55){
			thisFreq=thisFreq*(map(oscTune3, 0.55, 1.0, 1.0, 2.0));
		} else if (oscTune3<0.45){
			thisFreq=thisFreq*(map(oscTune3, 0.45, 0.0, 1.0, 0.5));
		} else {
			// do not adjust, give room in middle for zero
		}
	} else {
		thisFreq=SYNTH_TUNING*pow(2,(note - 69)/12.+pitchBend/pitchScale);
	}
	thisFreq=thisFreq*modWheel;
	return thisFreq;
}

inline void oscOn(Oscillator& osc, int8_t note, uint8_t velocity) {
	float v = velocityOn ? velocity/127. : 1;
	if (osc.note!=note) {
		/*
		if(osc1_wf_select==WF_SELECT_SAWTOOTH){
			osc.wf1->arbitraryWaveform(sawTable[note], 172);
		} else if(osc1_wf_select==WF_SELECT_SQUARE){
			osc.wf1->arbitraryWaveform(squareTable[note], 172);
		}
		if(osc2_wf_select==WF_SELECT_SAWTOOTH){
			osc.wf2->arbitraryWaveform(sawTable[note], 172);
		} else if(osc2_wf_select==WF_SELECT_SQUARE){
			osc.wf2->arbitraryWaveform(squareTable[note], 172);
		}
		if(osc3_wf_select==WF_SELECT_SAWTOOTH){
			osc.wf3->arbitraryWaveform(sawTable[note], 172);
		} else if(osc3_wf_select==WF_SELECT_SQUARE){
			osc.wf3->arbitraryWaveform(squareTable[note], 172);
		}
		*/

		osc.wf1->frequency(noteToFreq(note, 1));
		osc.wf2->frequency(noteToFreq(note, 2));
		osc.wf3->frequency(noteToFreq(note, 3));

		notesAdd(notesOn,note,velocity);
		if (envOn && !osc.velocity) osc.env->noteOn();
		if (env2On) osc.env2->noteOn();

		osc.wf1->amplitude(v*channelVolume*GAIN_OSC*oscVol1);
		osc.wf2->amplitude(v*channelVolume*GAIN_OSC*oscVol2);
		osc.wf3->amplitude(v*channelVolume*GAIN_OSC*oscVol3);

		osc.velocity = velocity;
		osc.note = note;
	} else if (velocity > osc.velocity) {
		osc.wf1->amplitude(v*channelVolume*GAIN_OSC*oscVol1);
		osc.wf2->amplitude(v*channelVolume*GAIN_OSC*oscVol2);
		osc.wf3->amplitude(v*channelVolume*GAIN_OSC*oscVol3);
		osc.velocity = velocity;
	}
	if (polyOn) {
		notes_pressed_now++;
	} else {
		notes_pressed_now=1;
	}
}

//////////////////////////////////////////////////////////////////////
// MIDI handlers
//////////////////////////////////////////////////////////////////////
Oscillator* OnNoteOffReal(uint8_t channel, uint8_t note, uint8_t velocity, bool ignoreSustain) {
	if (!omniOn && channel != SYNTH_MIDICHANNEL) return 0;

#if SYNTH_DEBUG>1
	SYNTH_SERIAL.println("NoteOff");
#endif
	int8_t lastNote = notesDel(notesPressed,note);

	// note off velocity is used later in mono mode to retrigger a still-held note. the velocity of the
	// last note played seems appropriate for the velocity of that retrigger, rather than whatever velocity
	// it was originally played with. that way crescendo and decrescendo can be done with trills
	velocity=lastVelocity;
	
	if (sustainPressed && !ignoreSustain) return 0;

	Oscillator *o=oscs;
	if (portamentoOn) {
		if (o->note == note) {
			if (lastNote != -1) {
				notesDel(notesOn,note);
				if (portamentoTime == 0) {
					portamentoPos = lastNote;
					portamentoDir = 0;
				} else {
					portamentoDir = lastNote > portamentoPos? 1 : -1;
					portamentoStep = fabs(lastNote-portamentoPos)/(portamentoTime);
				}
				oscOn(*o, lastNote, velocity);
			} else {
				oscOff(*o);
				portamentoPos = -1;
				portamentoDir = 0;
			}
		}
		if (oscs->note == note) {
			if (lastNote != -1) {
				notesDel(notesOn,o->note);
				oscOn(*o, lastNote, velocity);
			} else {
				oscOff(*o);
			}
		}
	}
	else if (polyOn) {
		Oscillator *end=oscs+NVOICES;
		do {
			if (o->note == note) break;
		} while (++o < end);
		if (o == end) return 0;
		oscOff(*o);
	} else {
		if (oscs->note == note) {
			if (lastNote != -1) {
				notesDel(notesOn,o->note);
				oscOn(*o, lastNote, velocity);
			} else {
				oscOff(*o);
			}
		}
	}
	
	return o;
}

void OnNoteOn(uint8_t channel, uint8_t note, uint8_t velocity) {
	if (!omniOn && channel != SYNTH_MIDICHANNEL) return;

#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.println("NoteOn");
#endif

	notesAdd(notesPressed,note,velocity);
	LFOupdate(true);

	Oscillator *o=oscs;
	if (portamentoOn) {
		if (portamentoTime == 0 || portamentoPos < 0) {
			portamentoPos = note;
			portamentoDir = 0;
		} else if (portamentoPos > -1) {
			portamentoDir  = note > portamentoPos ? 1 : -1;
			portamentoStep = fabs(note-portamentoPos)/(portamentoTime);
		}
		*notesOn = -1;
		oscOn(*o, note, velocity);
	} else if (polyOn) {
		Oscillator *curOsc=0, *end=oscs+NVOICES;
		if (sustainPressed && notesFind(notesOn,note)) {
			do {
				if (o->note == note) {
					// need to retrigger a sustained note. turn off and reuse this osc below when it retriggers.
					curOsc = OnNoteOffReal(channel,note,velocity,true);
					break;
				}
			} while (++o < end);
		}
		for (o=oscs; o < end && !curOsc; ++o) {
			if (o->note < 0) {
				curOsc = o;
				break;
			}
		}
		if (!curOsc && *notesOn != -1) {
#if SYNTH_DEBUG > 1
			SYNTH_SERIAL.println("Stealing voice");
#endif
			curOsc = OnNoteOffReal(channel,*notesOn,velocity,true);
		}
		if (!curOsc) return;
		oscOn(*curOsc, note, velocity);
	} else {
		*notesOn = -1;
		oscOn(*o, note, velocity);
	}

	return;
}

inline void OnNoteOff(uint8_t channel, uint8_t note, uint8_t velocity) {
	OnNoteOffReal(channel,note,velocity,false);
}

void OnAfterTouchPoly(uint8_t channel, uint8_t note, uint8_t value) {
#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.print("AfterTouchPoly: channel ");
	SYNTH_SERIAL.print(channel);
	SYNTH_SERIAL.print(", note ");
	SYNTH_SERIAL.print(note);
	SYNTH_SERIAL.print(", value ");
	SYNTH_SERIAL.println(value);
#endif
}

void OnControlChange(uint8_t channel, uint8_t control, uint8_t value) {

	// shiftcontrol is used for mapping of additional 127 params via holding a shift CC
	uint8_t shiftcontrol=control;
	if (shiftOn) shiftcontrol=127+control;

	// channel=99 is an indicator that the latching controllers should just set their value to value, not cycle through
	// the various values for that parameter
	if (!omniOn && channel != SYNTH_MIDICHANNEL && channel!=99) return;

	// loop through params, see if this control channel controls a particular param
	for (uint8_t c=0; c<PRG_COUNT_OF_VARS; ++c) {

		// osc tune
		if (c==PRG_OSC1_TUNE && shiftcontrol==CC_PARAM_MAP[PRG_OSC1_TUNE]){
			ProgramArr[c]=value;
			oscTune1 = value/127.;
			updateLayer();
			if (channel<99){
				//text2=(String)"O1 Tune = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_OSC2_TUNE && shiftcontrol==CC_PARAM_MAP[PRG_OSC2_TUNE]){
			ProgramArr[c]=value;
			oscTune2 = value/127.;
			updateLayer();
			if (channel<99){
				//text2=(String)"O2 Tune = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_OSC3_TUNE && shiftcontrol==CC_PARAM_MAP[PRG_OSC3_TUNE]){
			ProgramArr[c]=value;
			oscTune3 = value/127.;
			updateLayer();
			if (channel<99){
				//text2=(String)"O3 Tune = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		// env attack
		if (c==PRG_ENV_A && shiftcontrol==CC_PARAM_MAP[PRG_ENV_A]){
			ProgramArr[c]=value;
			// adding 0.0001 to hopefully stop the clicking
			envAttack = 0.0001+(value*5000./127.);
			updateEnvelope();
			if (channel<99){
				//text2=(String)"Env A = " + value;
			}
		}

		// env decay
		if (c==PRG_ENV_D && shiftcontrol==CC_PARAM_MAP[PRG_ENV_D]){
			ProgramArr[c]=value;
			envDecay = value*5000./127.;
			updateEnvelope();
			if (channel<99){
				//text2=(String)"Env D = " + value;
			}
		}

		if (c==PRG_ENV_S && shiftcontrol==CC_PARAM_MAP[PRG_ENV_S]){
			// sustain
			ProgramArr[c]=value;
			envSustain = value/127.;
			updateEnvelope();
			if (channel<99){
				//text2=(String)"Env S = " + value;
			}
		}

		if (c==PRG_ENV_R && shiftcontrol==CC_PARAM_MAP[PRG_ENV_R]){
			// release
			ProgramArr[c]=value;
			// adding 0.0001 to hopefully stop the clicking
			envRelease = 0.0001+(value*5000./127.);
			updateEnvelope();
			if (channel<99){
				//text2=(String)"Env R = " + value;
			}
		}

		if (c==PRG_FILT_ENV_A && shiftcontrol==CC_PARAM_MAP[PRG_FILT_ENV_A]){
			// filt attack
			ProgramArr[c]=value;
			// adding 0.0001 to hopefully stop the clicking
			env2Attack = 0.0001+(value*5000./127.);
			updateEnvelope2();
			// if (channel<99) text2=(String)"FEnv A = " + value;
		}

		if (c==PRG_FILT_ENV_D && shiftcontrol==CC_PARAM_MAP[PRG_FILT_ENV_D]){
			// filt decay
			ProgramArr[c]=value;
			env2Decay = value*11000./127.;
			updateEnvelope2();
			// if (channel<99) text2=(String)"FEnv D = " + value;
		}

		if (c==PRG_FILT_ENV_S && shiftcontrol==CC_PARAM_MAP[PRG_FILT_ENV_S]){
			// filt sustain
			ProgramArr[c]=value;
			env2Sustain = value/127.;
			updateEnvelope2();
			// if (channel<99) text2=(String)"FEnv S = " + value;
		}

		if (c==PRG_FILT_ENV_R && shiftcontrol==CC_PARAM_MAP[PRG_FILT_ENV_R]){
			// filt release
			ProgramArr[c]=value;
			// adding 0.0001 to hopefully stop the clicking
			env2Release = 0.0001+(value*11000./127.);
			updateEnvelope2();
			// if (channel<99) text2=(String)"FEnv R = " + value;
		}

		if (c==PRG_PORT_SPEED && shiftcontrol==CC_PARAM_MAP[PRG_PORT_SPEED]){
			// portamento time
			ProgramArr[c]=value;
			float portamentoRange = portamentoStep*portamentoTime;
			portamentoTime = value*value*value;
			portamentoStep = portamentoRange/portamentoTime;
			// if (channel<99) text2=(String)"Port = " + value;
		}

		if (c==PRG_MASTER_VOL && shiftcontrol==CC_PARAM_MAP[PRG_MASTER_VOL]){
			// volume
			ProgramArr[c]=value;
			channelVolume = value/127.;
			updateVolume();
			if (channel<99){
				// text2=(String)"Vol = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_BEND_SCALE && shiftcontrol==CC_PARAM_MAP[PRG_BEND_SCALE]){
			// pitch bend scale
			ProgramArr[c]=value;
			pitchScale = 12./value;

			if (channel<99){
				// text2=(String)"PBScal= " + value;
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_NOISE_AMT && shiftcontrol==CC_PARAM_MAP[PRG_NOISE_AMT]){
			// noise amt
			ProgramArr[c]=value;
			noiseAmt = value/127.;
			updateNoiseAmt();

			if (channel<99){
				// text2=(String)"Noise = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_OSC1_MIX && shiftcontrol==CC_PARAM_MAP[PRG_OSC1_MIX]){
			// osc volume
			ProgramArr[c]=value;
			oscVol1 = value/127.;
			updateVolume();
			if (channel<99){
				// text2=(String)"O1 Vol = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_OSC2_MIX && shiftcontrol==CC_PARAM_MAP[PRG_OSC2_MIX]){
			// osc volume
			ProgramArr[c]=value;
			oscVol2 = value/127.;
			updateVolume();
			if (channel<99){
				// text2=(String)"O2 Vol = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
		}

		if (c==PRG_OSC3_MIX && shiftcontrol==CC_PARAM_MAP[PRG_OSC3_MIX]){
			// osc volume
			ProgramArr[c]=value;
			oscVol3 = value/127.;
			updateVolume();
			if (channel<99){
				// text2=(String)"O3 Vol = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			} 
		}

		if (c==PRG_LFO_SPEED && shiftcontrol==CC_PARAM_MAP[PRG_LFO_SPEED]){
			// LFO1 speed
			ProgramArr[c]=value;
			float xSpeed = 1.-(value / 127.);
			xSpeed = pow(100, (xSpeed - 1));
			LFOspeed = (70000 * xSpeed)-500;
			if (channel<99){
				// text2=(String)"LFO Sp = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
			if (menu==MENU_LFO){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SPD", (String)LFOspeed);
#endif
			}
		}

		if (c==PRG_LFO_DEPTH && shiftcontrol==CC_PARAM_MAP[PRG_LFO_DEPTH]){
			// LFO1 depth
			ProgramArr[c]=value;
			float xDepth = value / 127.;
			LFOdepth = xDepth;
			if (channel<99){
				// text2=(String)"LFO Dp = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
			if (menu==MENU_LFO){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "DEP", (String)LFOdepth);
#endif
			}
		}

		if (c==PRG_PULSE_WIDTH && shiftcontrol==CC_PARAM_MAP[PRG_PULSE_WIDTH]){
			pulseWidth = (value/127.)*0.9+0.05;
			updatePulseWidth();
			ProgramArr[c]=pulseWidth;
			// if (channel<99) text2=(String)"PWidth= " + pulseWidth;
		}

		if (c==PRG_FILT_OCT && shiftcontrol==CC_PARAM_MAP[PRG_FILT_OCT]){
			// filter octaves
			ProgramArr[c]=value;
			filtOct = 7.*value/127.;
			updateFilter();
			if (channel<99){
				// text2=(String)"F Oct = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
			if (menu==MENU_FILT){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "OCT", (String)filtOct);
#endif
			}
		}

		if (c==PRG_FILT_RES && shiftcontrol==CC_PARAM_MAP[PRG_FILT_RES]){
			// filter resonance
			//filtReso = value*4.1/127.+0.9;
			ProgramArr[c]=value;
			filtReso = (1.0*value)/127;
			filtReso=map(filtReso, 0, 1, 1.11, 5.0);
			updateFilter();
			if (channel<99){
				// text2=(String)"F Res = " + value;
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
			if (menu==MENU_FILT){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 100, 34, 100, 80, 105, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "RES", (String)filtReso);
#endif
			}
		}

		if (c==PRG_FILT_FREQ && shiftcontrol==CC_PARAM_MAP[PRG_FILT_FREQ]){
			// filter frequency
			//filtFreq = value/2.5*AUDIO_SAMPLE_RATE_EXACT/127.;
			ProgramArr[c]=value;
			filtFreq = (1.0*value)/127;
			filtFreq=pow(filtFreq, 3)*17000;
			updateFilter();
			if (channel<99){
				// text2=(String)"F Freq = " + int(filtFreq);
				// limit oled update speed for things that could cause a zippering to the sound
				if (notes_pressed_now>0) next_oled_update_ms=millis()+oled_update_ms;
			}
			if (menu==MENU_FILT){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 0, 34, 100, 80, 5, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "FREQ", (String)filtFreq);
#endif
			}
		}

		if (c==PRG_REVERB_ROOMSIZE && shiftcontrol==CC_PARAM_MAP[PRG_REVERB_ROOMSIZE]){
			ProgramArr[c]=value;
			reverbRoomsize=(1.0*value)/127;
			updateReverb();
		}

		if (c==PRG_REVERB_DAMPING && shiftcontrol==CC_PARAM_MAP[PRG_REVERB_DAMPING]){
			ProgramArr[c]=value;
			reverbDamping=(1.0*value)/127;
			updateReverb();
		}

		if (c==PRG_REVERB_MIX && shiftcontrol==CC_PARAM_MAP[PRG_REVERB_MIX]){
			ProgramArr[c]=value;
			reverbMix=(1.0*value)/127;
			updateReverb();
		}

		if (c==PRG_LFO_DEST && shiftcontrol==CC_PARAM_MAP[PRG_LFO_DEST]){
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				LFOdest=value;
			} else if (value>=127){
				LFOdest++;
				if (LFOdest>=LFO_COUNT_OF_DESTS) LFOdest=0;
				ProgramArr[c]=LFOdest;
				// text2=(String)"LFO DEST " + LFOdest;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				LFOdest=value-1;
				if (LFOdest<0) LFOdest=0;
				if (LFOdest>=LFO_COUNT_OF_DESTS) LFOdest=0;
				ProgramArr[c]=LFOdest;
			}
			if (menu==MENU_LFO){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 100, 114, 100, 80, 105, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "DEST", (String)LFOdest);
#endif
			}
		}

		if (c==PRG_LFO_MODE && shiftcontrol==CC_PARAM_MAP[PRG_LFO_MODE]){
			// LFO mode
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				LFOmode=value;
			} else if (value>=127){
				LFOmode++;
				if (LFOmode>=LFO_COUNT_OF_MODES) LFOmode=0;
				ProgramArr[c]=LFOmode;
				// text2=(String)"LFO = " + LFOmode;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				LFOmode=value-1;
				if (LFOmode<0) LFOmode=0;
				if (LFOmode>=LFO_COUNT_OF_MODES) LFOmode=0;
				ProgramArr[c]=LFOmode;
			}
			if (menu==MENU_LFO){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "MOD", (String)LFOmode);
#endif
			}
		}

		if (c==PRG_OSC1_ARB && shiftcontrol==CC_PARAM_MAP[PRG_OSC1_ARB]){
			// osc1 arbitrary waveform selection
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				osc1_wf_select=value;
			} else if (value>=127){
				osc1_wf_select++;
				if (osc1_wf_select>=WF_SELECT_COUNT_OF_SELECTS) osc1_wf_select=0;
				ProgramArr[c]=osc1_wf_select;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				osc1_wf_select=value-1;
				if (osc1_wf_select<0) osc1_wf_select=0;
				if (osc1_wf_select>=WF_SELECT_COUNT_OF_SELECTS) osc1_wf_select=0;
				ProgramArr[c]=osc1_wf_select;
			}

			// handle arbitrary waveforms vs stock waveforms
			if (osc1_wf_select==WF_SELECT_STOCK_SQUARE){
				osc1_wf=WAVEFORM_BANDLIMIT_PULSE;
				// if (channel<99) text2=(String)"WF1 = PULSE"; 
			} else if (osc1_wf_select==WF_SELECT_STOCK_SINE){
				osc1_wf=WAVEFORM_SINE;
				// if (channel<99) text2=(String)"WF1 = SINE"; 
			} else if (osc1_wf_select==WF_SELECT_SAWTOOTH){
				osc1_wf=WAVEFORM_BANDLIMIT_SAWTOOTH;
				// 7 == arbitrary index
				//osc1_wf=7;
				// if (channel<99) text2=(String)"WF1 = SAW";
			} else if (osc1_wf_select==WF_SELECT_SQUARE){
				osc1_wf=WAVEFORM_BANDLIMIT_SQUARE;
				// 7 == arbitrary index
				//osc1_wf=7;
				// if (channel<99) text2=(String)"WF1 = SQUARE";
			}
			updateWaveform();
		}

		if (c==PRG_OSC2_ARB && shiftcontrol==CC_PARAM_MAP[PRG_OSC2_ARB]){
			// osc2 arbitrary waveform selection
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				osc2_wf_select=value;
			} else if (value>=127){
				osc2_wf_select++;
				if (osc2_wf_select>=WF_SELECT_COUNT_OF_SELECTS) osc2_wf_select=0;
				ProgramArr[c]=osc2_wf_select;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				osc2_wf_select=value-1;
				if (osc2_wf_select<0) osc2_wf_select=0;
				if (osc2_wf_select>=WF_SELECT_COUNT_OF_SELECTS) osc2_wf_select=0;
				ProgramArr[c]=osc2_wf_select;
			}

			// handle arbitrary waveforms vs stock waveforms
			if (osc2_wf_select==WF_SELECT_STOCK_SQUARE){
				osc2_wf=WAVEFORM_BANDLIMIT_PULSE;
				// if (channel<99) text2=(String)"WF2 = PULSE"; 
			} else if (osc2_wf_select==WF_SELECT_STOCK_SINE){
				osc2_wf=WAVEFORM_SINE;
				// if (channel<99) text2=(String)"WF2 = SINE"; 
			} else if (osc2_wf_select==WF_SELECT_SAWTOOTH){
				osc2_wf=WAVEFORM_BANDLIMIT_SAWTOOTH;
				// 7 == arbitrary index
				//osc2_wf=7;
				// if (channel<99) text2=(String)"WF2 = SAW";
			} else if (osc2_wf_select==WF_SELECT_SQUARE){
				osc2_wf=WAVEFORM_BANDLIMIT_SQUARE;
				// 7 == arbitrary index
				//osc2_wf=7;
				// if (channel<99) text2=(String)"WF2 = SQUARE";
			}
			updateWaveform();
		}

		if (c==PRG_OSC3_ARB && shiftcontrol==CC_PARAM_MAP[PRG_OSC3_ARB]){
			// osc3 arbitrary waveform selection
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				osc3_wf_select=value;
			} else if (value>=127){
				osc3_wf_select++;
				if (osc3_wf_select>=WF_SELECT_COUNT_OF_SELECTS) osc3_wf_select=0;
				ProgramArr[c]=osc3_wf_select;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				osc3_wf_select=value-1;
				if (osc3_wf_select<0) osc3_wf_select=0;
				if (osc3_wf_select>=WF_SELECT_COUNT_OF_SELECTS) osc3_wf_select=0;
				ProgramArr[c]=osc3_wf_select;
			}

			// handle arbitrary waveforms vs stock waveforms
			if (osc3_wf_select==WF_SELECT_STOCK_SQUARE){
				osc3_wf=WAVEFORM_BANDLIMIT_PULSE;
				// if (channel<99) text2=(String)"WF3 = PULSE"; 
			} else if (osc3_wf_select==WF_SELECT_STOCK_SINE){
				osc3_wf=WAVEFORM_SINE;
				// if (channel<99) text2=(String)"WF3 = SINE"; 
			} else if (osc3_wf_select==WF_SELECT_SAWTOOTH){
				osc3_wf=WAVEFORM_BANDLIMIT_SAWTOOTH;
				// 7 == arbitrary index
				//osc3_wf=7;
				// if (channel<99) text2=(String)"WF3 = SAW";
			} else if (osc3_wf_select==WF_SELECT_SQUARE){
				osc3_wf=WAVEFORM_BANDLIMIT_SQUARE;
				// 7 == arbitrary index
				//osc3_wf=7;
				// if (channel<99) text2=(String)"WF3 = SQUARE";
			}
			updateWaveform();
		}

		if (c==PRG_FILT_MODE && shiftcontrol==CC_PARAM_MAP[PRG_FILT_MODE]){
			// filter mode
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				FILTERmode=value;
				updateFilterMode();
			} else if (value>=127){
				FILTERmode++;
				if (FILTERmode >= FILTERMODE_COUNT_OF_MODES) FILTERmode=0;
				ProgramArr[c]=FILTERmode;
				updateFilterMode();
				// if (channel<99) text2=(String)"F Mode = " + FILTERmode;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				FILTERmode=value-1;
				if (FILTERmode<0) FILTERmode=0;
				if (FILTERmode>=FILTERMODE_COUNT_OF_MODES) FILTERmode=0;
				ProgramArr[c]=FILTERmode;
				updateFilterMode();
			}
			if (menu==MENU_FILT){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 0, 114, 100, 80, 5, 136, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "MOD", (String)FILTERmode);
#endif
			}
		}


		if (c==PRG_LFO_SHAPE && shiftcontrol==CC_PARAM_MAP[PRG_LFO_SHAPE]){
			// LFO shape
			if (channel==99){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				LFOshape=value;
			} else if (value>=127){
				LFOshape++;
				if (LFOshape>=LFO_COUNT_OF_SHAPES) LFOshape=0;
				ProgramArr[c]=LFOshape;
				// if (channel<99) text2=(String)"LFO Shape = " + LFOshape;
			} else if (value>0){
				// loading a specific value, assuming 127 only is used when latch button is pressed on midi controller
				LFOshape=value-1;
				if (LFOshape<0) LFOshape=0;
				if (LFOshape>=LFO_COUNT_OF_SHAPES) LFOshape=0;
				ProgramArr[c]=LFOshape;
			}
			if (menu==MENU_LFO){
#ifdef USE_TOUCHSCREEN
				menu_drawbutton(3, 200, 34, 100, 80, 205, 56, ILI9341_YELLOW, 0XBDF7, ILI9341_RED, "SHAP", (String)LFOshape);
#endif
			}
		}

		if (c==PRG_POLY_MODE && shiftcontrol==CC_PARAM_MAP[PRG_POLY_MODE]){
			// poly mode
			if (channel==99){
				if (value==1){
					polyOn=true;
					portamentoOn=false;
				} else {
					polyOn=false;
					portamentoOn=true;
				}
				updatePolyMode();
			} else if (value==1){
				// turn on poly mode
				polyOn=true;
				portamentoOn=false;
				updatePolyMode();
				// text2=(String)"Poly Mode On";
			} else {
				// turn off poly mode
				polyOn=false;
				portamentoOn=true;
				updatePolyMode();
				// text2=(String)"Poly Mode Off";
			}
			ProgramArr[c]=polyOn;
		}
	}

	// do not refer to shiftcontrol for things that you want to work regardless of whether shift is held. just use control
	
	if (control==1){
		modAmount=value/127.;
#if SYNTH_DEBUG > 2
	SYNTH_SERIAL.print("modAmount=");
	SYNTH_SERIAL.println(modAmount);
#endif
	}

	if (control==59){
		if (value==1){
			// shift is pressed
			shiftOn=true;
		} else {
			shiftOn=false;
		}
	}

	if (control==115){
		if (value >= 127){
			// load patch
			load_program();
		}
	} else if (control==117){
		if (value >= 127){
			// save patch
			save_program();
		}
	} else if (control==112){
		if (value >= 127){
			// previous patch
			// next patch
			patch_number--;
			if (patch_number<0) patch_number=0;
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.print("Next patch: ");
	SYNTH_SERIAL.println(patch_number);
#endif
			// text3=(String)"Patch " + patch_number;
		}
#ifdef USE_TOUCHSCREEN
		menu_banner((String)"P " + patch_number);
#endif
	} else if (control==113){
		if (value >= 127){
			// next patch
			patch_number++;
			if (patch_number>=50) patch_number=50;
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.print("Next patch: ");
	SYNTH_SERIAL.println(patch_number);
#endif
			// text3=(String)"Patch " + patch_number;
		}
#ifdef USE_TOUCHSCREEN
		menu_banner((String)"P " + patch_number);
#endif
	} else if (control==114){
		if (value >= 127){
			init_program();
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.println("init program:");
#endif
		}
	} else if (control==64){
		// sustain/damper pedal
		if (value > 63) sustainPressed = true;
		else {
			sustainPressed = false;
			Oscillator *o=oscs, *end=oscs+NVOICES;
			do {
				if (o->note != -1 && !notesFind(notesPressed,o->note)) oscOff(*o);
			} while (++o < end);
		}
	}

	/*
	case x: // pulse width
		pulseWidth = (value/127.)*0.9+0.05;
		updatePulseWidth();
		break;
	case x: // controller reset
		resetAll();
		break;
	case x: // all notes off
		allOff();
		break;
	case x: // omni off
		allOff();
		omniOn = false;
		break;
	case x: // omni on
		allOff();
		omniOn = true;
		break;
	case x: // filter attenuation
		filtAtt = value/127.;
		updateFilterMode();
		break;
	case x: // fix volume
		switch (value) {
		case 0:
			velocityOn = false;
			break;
		case 1:
			velocityOn = true;
			break;
		default:
			velocityOn = !velocityOn;
			break;
		}
		break;
	case x: // pan
		panorama = value/127.;
		updatePan();
		break;
	case x: // envelope mode
		allOff();
		envOn = !envOn;
		updateEnvelopeMode();
		break;
	case x: // flanger toggle
		if (value < 2)
				flangerOn = bool(value);
		else
				flangerOn = !flangerOn;
		updateFlanger();
		break;
	case x: // flanger offset
		flangerOffset = int(value/127.*8)*DELAY_LENGTH/8;
		updateFlanger();
		break;
	case x: // flanger depth
		flangerDepth = int(value/127.*8)*DELAY_LENGTH/8;
		updateFlanger();
		break;
	case x: // flanger coarse frequency
		break;
		flangerFreqCoarse = value/127.*10.;
		updateFlanger();
		break;
	case x: // flanger fine frequency
		flangerFreqFine = value/127.;
		updateFlanger();
		break;
	case x: // pitch range in semitones
		pitchScale = 12./value;
		break;
	*/

#if SYNTH_DEBUG > 2
	SYNTH_SERIAL.print("Control Change: channel ");
	SYNTH_SERIAL.print(channel);
	SYNTH_SERIAL.print(", control ");
	SYNTH_SERIAL.print(control);
	SYNTH_SERIAL.print(", value ");
	SYNTH_SERIAL.println(value);
#endif
	CC_display=(String)"CC" + control + "=" + value;;
}

void OnPitchChange(uint8_t channel, int pitch) {
	if (!omniOn && channel != SYNTH_MIDICHANNEL) return;

#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.print("PitchChange: channel ");
	SYNTH_SERIAL.print(channel);
	SYNTH_SERIAL.print(", pitch ");
	SYNTH_SERIAL.println(pitch);
#endif

#ifdef USB_MIDI
	/*
	if (pitch == 8192)
		pitchBend = 0;
	else
		pitchBend = (pitch-8192)/8192.;
	*/
	pitchBend = pitch/8192.;
#else
	pitchBend = pitch/8192.;
#endif
	
	updatePitch();
}

void OnProgramChange(uint8_t channel, uint8_t program) {
	if (!omniOn && channel!=SYNTH_MIDICHANNEL) return;

	patch_number=program;
	if (patch_number>=50) patch_number=50;
	// text3=(String)"Patch " + patch_number;

#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.print("ProgramChange: channel ");
	SYNTH_SERIAL.print(channel);
	SYNTH_SERIAL.print(", program ");
	SYNTH_SERIAL.println(program);
#endif
}

void OnAfterTouch(uint8_t channel, uint8_t pressure) {
	if (!omniOn && channel!=SYNTH_MIDICHANNEL) return;

	modAmount=0.5*pressure/127.;
#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.print("AfterTouch: channel ");
	SYNTH_SERIAL.print(channel);
	SYNTH_SERIAL.print(", pressure ");
	SYNTH_SERIAL.println(pressure);
#endif
}

void OnSysEx( const uint8_t *data, uint16_t length, bool complete) {
#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.print("SysEx: length ");
	SYNTH_SERIAL.print(length);
	SYNTH_SERIAL.print(", complete ");
	SYNTH_SERIAL.println(complete);
#endif
}

void OnRealTimeSystem(uint8_t realtimebyte) {
#if SYNTH_DEBUG > 1
	SYNTH_SERIAL.print("RealTimeSystem: ");
	SYNTH_SERIAL.println(realtimebyte);
#endif
}

/*
void OnTimeCodeQFrame(uint16_t data)
{
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.print("TimeCodeQuarterFrame: ");
	SYNTH_SERIAL.println(data);
#endif
}
*/
				
//////////////////////////////////////////////////////////////////////
// Debugging functions
//////////////////////////////////////////////////////////////////////
#if SYNTH_DEBUG > 0
float   statsCpu = 0;
uint8_t statsMem = 0;

/*
void oscDump(uint8_t idx) {
	SYNTH_SERIAL.print("Oscillator ");
	SYNTH_SERIAL.print(idx);
	oscDump(oscs[idx]);
}

void oscDump(const Oscillator& o) {
	SYNTH_SERIAL.print(" note=");
	SYNTH_SERIAL.print(o.note);
	SYNTH_SERIAL.print(", velocity=");
	SYNTH_SERIAL.println(o.velocity);  
}
*/

inline void notesDump(int8_t* notes) {
	for (uint8_t i=0; i<NVOICES; ++i) {
		SYNTH_SERIAL.print(' ');
		SYNTH_SERIAL.print(notes[i]);
	}
	SYNTH_SERIAL.println();
}

inline void printResources( float cpu, uint8_t mem) {
	SYNTH_SERIAL.print( "CPU Usage: ");
	SYNTH_SERIAL.print(cpu);
	SYNTH_SERIAL.print( "%, Memory: ");
	SYNTH_SERIAL.println(mem);
}

void performanceCheck() {
	static unsigned long last = 0;
	unsigned long now = millis();
	if ((now-last)>1000) {
		last = now;
		float cpu = AudioProcessorUsageMax();
		uint8_t mem = AudioMemoryUsageMax();
		if( (statsMem!=mem) || fabs(statsCpu-cpu)>1) {
			printResources( cpu, mem);
		}   
		AudioProcessorUsageMaxReset();
		AudioMemoryUsageMaxReset();
		last = now;
		statsCpu = cpu;
		statsMem = mem;
	}
}

void printInfo() {
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("Master Volume:        ");
	SYNTH_SERIAL.println(masterVolume);
	SYNTH_SERIAL.print("OSC1 Waveform  :      ");
	SYNTH_SERIAL.println(osc1_wf);
	SYNTH_SERIAL.print("OSC2 Waveform:        ");
	SYNTH_SERIAL.println(osc2_wf);
	SYNTH_SERIAL.print("OSC3 Waveform:        ");
	SYNTH_SERIAL.println(osc3_wf);
	SYNTH_SERIAL.print("Noise Amount:         ");
	SYNTH_SERIAL.println(noiseAmt);
	SYNTH_SERIAL.print("Poly On:              ");
	SYNTH_SERIAL.println(polyOn);
	SYNTH_SERIAL.print("Omni On:              ");
	SYNTH_SERIAL.println(omniOn);
	SYNTH_SERIAL.print("Velocity On:          ");
	SYNTH_SERIAL.println(velocityOn);
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("Sustain Pressed:      ");
	SYNTH_SERIAL.println(sustainPressed);
	SYNTH_SERIAL.print("Channel Volume:       ");
	SYNTH_SERIAL.println(channelVolume);
	SYNTH_SERIAL.print("Panorama:             ");
	SYNTH_SERIAL.println(panorama);
	SYNTH_SERIAL.print("Pulse Width:          ");
	SYNTH_SERIAL.println(pulseWidth);
	SYNTH_SERIAL.print("Pitch Bend:           ");
	SYNTH_SERIAL.println(pitchBend);
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("Filter Mode:          ");
	SYNTH_SERIAL.println(FILTERmode);
	SYNTH_SERIAL.print("Filter Octave:        ");
	SYNTH_SERIAL.println(filtOct);
	SYNTH_SERIAL.print("Filter Frequency:     ");
	SYNTH_SERIAL.println(filtFreq);
	SYNTH_SERIAL.print("Filter Resonance:     ");
	SYNTH_SERIAL.println(filtReso);
	SYNTH_SERIAL.print("Filter Attenuation:   ");
	SYNTH_SERIAL.println(filtAtt);
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("LFO Mode:          ");
	SYNTH_SERIAL.println(LFOmode);
	SYNTH_SERIAL.print("LFO Speed:     ");
	SYNTH_SERIAL.println(LFOspeed);
	SYNTH_SERIAL.print("LFO Depth:     ");
	SYNTH_SERIAL.println(LFOdepth);
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("Envelope On:          ");
	SYNTH_SERIAL.println(envOn);
	SYNTH_SERIAL.print("Envelope Delay:       ");
	SYNTH_SERIAL.println(envDelay);
	SYNTH_SERIAL.print("Envelope Attack:      ");
	SYNTH_SERIAL.println(envAttack);
	SYNTH_SERIAL.print("Envelope Hold:        ");
	SYNTH_SERIAL.println(envHold);
	SYNTH_SERIAL.print("Envelope Decay:       ");
	SYNTH_SERIAL.println(envDecay);
	SYNTH_SERIAL.print("Envelope Sustain:     ");
	SYNTH_SERIAL.println(envSustain);
	SYNTH_SERIAL.print("Envelope Release:     ");
	SYNTH_SERIAL.println(envRelease);
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("Envelope2 On:          ");
	SYNTH_SERIAL.println(env2On);
	SYNTH_SERIAL.print("Envelope2 Delay:       ");
	SYNTH_SERIAL.println(env2Delay);
	SYNTH_SERIAL.print("Envelope2 Attack:      ");
	SYNTH_SERIAL.println(env2Attack);
	SYNTH_SERIAL.print("Envelope2 Hold:        ");
	SYNTH_SERIAL.println(env2Hold);
	SYNTH_SERIAL.print("Envelope2 Decay:       ");
	SYNTH_SERIAL.println(env2Decay);
	SYNTH_SERIAL.print("Envelope2 Sustain:     ");
	SYNTH_SERIAL.println(env2Sustain);
	SYNTH_SERIAL.print("Envelope2 Release:     ");
	SYNTH_SERIAL.println(env2Release);
	SYNTH_SERIAL.println();
	/*
	SYNTH_SERIAL.print("Flanger On:           ");
	SYNTH_SERIAL.println(flangerOn);
	SYNTH_SERIAL.print("Flanger Offset:       ");
	SYNTH_SERIAL.println(flangerOffset);
	SYNTH_SERIAL.print("Flanger Depth:        ");
	SYNTH_SERIAL.println(flangerDepth);
	SYNTH_SERIAL.print("Flanger Freq. Coarse: ");
	SYNTH_SERIAL.println(flangerFreqCoarse);
	SYNTH_SERIAL.print("Flanger Freq. Fine:   ");
	SYNTH_SERIAL.println(flangerFreqFine);
	*/
	SYNTH_SERIAL.print("Delay Line Length:    ");
	SYNTH_SERIAL.println(DELAY_LENGTH);
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.print("Portamento On:        ");
	SYNTH_SERIAL.println(portamentoOn);
	SYNTH_SERIAL.print("Portamento Time:      ");
	SYNTH_SERIAL.println(portamentoTime);
	SYNTH_SERIAL.print("Portamento Step:      ");
	SYNTH_SERIAL.println(portamentoStep);
	SYNTH_SERIAL.print("Portamento Direction: ");
	SYNTH_SERIAL.println(portamentoDir);
	SYNTH_SERIAL.print("Portamento Position:  ");
	SYNTH_SERIAL.println(portamentoPos);
}

void selectCommand(char c) {
	switch (c) {
	case '\r':
		SYNTH_SERIAL.println();
		break;
	case 'b':
		// print voice statistics
		SYNTH_SERIAL.print("Notes Pressed:");
		notesDump(notesPressed);
		SYNTH_SERIAL.print("Notes On:     ");
		notesDump(notesOn);
		break;
	case 'o':
		// print oscillator status
		for (uint8_t i=0; i<NVOICES; ++i)
				//oscDump(i);
		break;
	case 's':
		// print cpu and mem usage
		printResources(statsCpu,statsMem);
		break;
	case 'r':
		// reset parameters
		resetAll();
		break;
	case 'i':
		// print info
		printInfo();
		break;
	case '\t':
		// reboot Teensy
		*(uint32_t*)0xE000ED0C = 0x5FA0004;
		break;
	case ' ':
		// send note off
		allOff();
		break;
	default:
		break;
	}
}

#endif

//////////////////////////////////////////////////////////////////////
// setup() and loop()
//////////////////////////////////////////////////////////////////////
void setup() {
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.begin(115200);
#endif
	
	// setup sd card
	if (!SD.begin(BUILTIN_SDCARD)){
		sdcard_enabled=false;
#if SYNTH_DEBUG > 0
		Serial.println("could not initialize sd card");
#endif
	} else {
#if SYNTH_DEBUG > 0
		Serial.println("sd card initialized");
#endif
	}

  // declare the ledPin as an OUTPUT:
  //pinMode(ledPin, OUTPUT);  
	//digitalWrite(ledPin, HIGH);

#ifdef USE_TOUCHSCREEN
  //tft.setClock(10000000);
  pinMode(SD_CS, OUTPUT);
  digitalWrite(SD_CS, HIGH);
  tft.begin();
  //tft.setClock(60000000);
  tft.setRotation(1);
  tft.fillScreen(ILI9341_BLACK);
  ts.begin();
  ts.setRotation(1);
  while (!Serial && (millis() <= 1000));
#endif

	init_cc_param_map();

	AudioMemory(AMEMORY);
#if AUDIO_BOARD_TYPE==0
	sgtl5000_1.enable();
	sgtl5000_1.unmuteHeadphone();
	sgtl5000_1.volume(masterVolume);
#endif

	resetAll();

	/*
	flangerL.begin(delaylineL,DELAY_LENGTH,FLANGE_DELAY_PASSTHRU,0,0);
	flangerR.begin(delaylineR,DELAY_LENGTH,FLANGE_DELAY_PASSTHRU,0,0);
	updateFlanger();
	*/

	mixer9.gain(0, 1);
	mixer10.gain(0, 1);
	mixer11.gain(0, 1);
	mixer12.gain(0, 1);
	mixer13.gain(0, 1);
	mixer14.gain(0, 1);
	mixer15.gain(0, 1);
	mixer16.gain(0, 1);

	mixer9.gain(1, 1);
	mixer10.gain(1, 1);
	mixer11.gain(1, 1);
	mixer12.gain(1, 1);
	mixer13.gain(1, 1);
	mixer14.gain(1, 1);
	mixer15.gain(1, 1);
	mixer16.gain(1, 1);

	mixer9.gain(2, 1);
	mixer10.gain(2, 1);
	mixer11.gain(2, 1);
	mixer12.gain(2, 1);
	mixer13.gain(2, 1);
	mixer14.gain(2, 1);
	mixer15.gain(2, 1);
	mixer16.gain(2, 1);

	reverb1.roomsize(1.0);
	reverb1.damping(0.9);
	mixerL2.gain(0, 1);
	mixerL2.gain(1, 1);

#ifdef USB_MIDI
	// see arduino/hardware/teensy/avr/libraries/USBHost_t36/USBHost_t36.h
	myusb.begin();
	usbMIDI1.setHandleNoteOff(OnNoteOff);
	usbMIDI1.setHandleNoteOn(OnNoteOn);
	usbMIDI1.setHandleVelocityChange(OnAfterTouchPoly);
	usbMIDI1.setHandleControlChange(OnControlChange);
	usbMIDI1.setHandlePitchChange(OnPitchChange);
	usbMIDI1.setHandleProgramChange(OnProgramChange);
	usbMIDI1.setHandleAfterTouch(OnAfterTouch);
	usbMIDI1.setHandleSysEx(OnSysEx);
	//usbMIDI1.setHandleRealTimeSystem(OnRealTimeSystem);
	//usbMIDI1.setHandleTimeCodeQuarterFrame(OnTimeCodeQFrame);
	usbMIDI2.setHandleNoteOff(OnNoteOff);
	usbMIDI2.setHandleNoteOn(OnNoteOn);
	usbMIDI2.setHandleVelocityChange(OnAfterTouchPoly);
	usbMIDI2.setHandleControlChange(OnControlChange);
	usbMIDI2.setHandlePitchChange(OnPitchChange);
	usbMIDI2.setHandleProgramChange(OnProgramChange);
	usbMIDI2.setHandleAfterTouch(OnAfterTouch);
	usbMIDI2.setHandleSysEx(OnSysEx);
	//usbMIDI2.setHandleRealTimeSystem(OnRealTimeSystem);
	//usbMIDI2.setHandleTimeCodeQuarterFrame(OnTimeCodeQFrame);
#else
	// see arduino/hardware/teensy/avr/libraries/MIDI/src/MIDI.h
	MIDI.begin();
	MIDI.setHandleNoteOff(OnNoteOff);
	MIDI.setHandleNoteOn(OnNoteOn);
	MIDI.setHandleAfterTouchPoly(OnAfterTouchPoly);
	MIDI.setHandleControlChange(OnControlChange);
	MIDI.setHandlePitchBend(OnPitchChange);
	MIDI.setHandleProgramChange(OnProgramChange);
	MIDI.setHandleAfterTouchChannel(OnAfterTouch);
	// the following functions need a different callback signature but they are
	// not used anyways, so...
	//MIDI.setHandleSystemExclusive(OnSysEx);
	//MIDI.setHandleTimeCodeQuarterFrame(OnTimeCodeQFrame);
#endif
 
#if SYNTH_DEBUG > 0
	SYNTH_SERIAL.println();
	SYNTH_SERIAL.println("TeensySynth v0.1");
#ifdef USB_MIDI
	SYNTH_SERIAL.println("USB_MIDI enabled");
#else
	SYNTH_SERIAL.println("UART_MIDI enabled");
#endif // USB_MIDI
#endif // SYNTH_DEBUG
}

void loop() {
#ifdef USB_MIDI
	usbMIDI1.read();
	usbMIDI2.read();
#else
	MIDI.read();
#endif

	// hardwired pots handled here
	// filter
#ifdef FILTERPIN
	int this_filter_value=analogRead(FILTERPIN);
	filtFreq = (1.0*this_filter_value)/1024;
	filtFreq=pow(filtFreq, 3)*17000;
	updateFilter();
#endif

	// resonance
#ifdef RESONANCEPIN
	int this_res_value=analogRead(RESONANCEPIN);
	filtReso = (1.0*this_res_value)/1024;
	filtReso=map(filtReso, 0, 1, 1.11, 5.0);
	updateFilter();
#endif

	// Volume
	updateMasterVolume();

  LFOupdate(false);
	updatePortamento();

	if (millis()>=next_modTime){
		if (modDirection==1){
			modPosition=modPosition+modStep;
		} else {
			modPosition=modPosition-modStep;
		}
		if (modPosition>modRange){
			modDirection=-1;
			modPosition=modRange;
		} else if (modPosition<(0.-modRange)){
			modDirection=1;
			modPosition=0.-modRange;
		}
		modWheel=1.+(modPosition*modAmount);
		next_modTime=millis()+modTime;
#if SYNTH_DEBUG > 2
			SYNTH_SERIAL.print("modWheel=");
			SYNTH_SERIAL.print(modWheel);
			SYNTH_SERIAL.print("  modAmount=");
			SYNTH_SERIAL.print(modAmount);
			SYNTH_SERIAL.print("  modPosition=");
			SYNTH_SERIAL.println(modPosition);
#endif
		updatePitch();
	}

#if SYNTH_DEBUG > 0
	performanceCheck();
	while (SYNTH_SERIAL.available())
		selectCommand(SYNTH_SERIAL.read());
#endif

#ifdef USE_TOUCHSCREEN
  nr++;
  boolean istouched = ts.touched();
  if (istouched) {
    TS_Point p = ts.getPoint();
    if (!wastouched && millis()>=next_touched_ms) {
			next_touched_ms=millis()+next_touched_waittime;

			// scale touched x/y to match the 320x240 tft display grid

			scale_touch(p.x, p.y);
			menu_touch(scaled_x, scaled_y);

#if SYNTH_DEBUG > 1
			SYNTH_SERIAL.print("touch x=");
			SYNTH_SERIAL.print(p.x);
			SYNTH_SERIAL.print(" y=");
			SYNTH_SERIAL.print(p.y);
			SYNTH_SERIAL.print(" scaled x=");
			SYNTH_SERIAL.print(scaled_x);
			SYNTH_SERIAL.print(" y=");
			SYNTH_SERIAL.println(scaled_y);
#endif
			//menu_touch(p.x, p.y);
			/*
      tft.fillScreen(ILI9341_BLACK);
      tft.setTextColor(ILI9341_YELLOW);
      tft.setFont(Arial_60);
      tft.setCursor(60, 80);
      tft.print("Touch");
			*/
    }

		// detect dragging, but only on certain screens
    if (millis()>=next_touched_ms) {
			if (menu==MENU_SET_CC){
				menu_slider(p.x, p.y);
			}
		}

		/*
    tft.fillRect(100, 150, 140, 60, ILI9341_BLACK);
    tft.setTextColor(ILI9341_GREEN);
    tft.setFont(Arial_24);
    tft.setCursor(100, 150);
    tft.print("X = ");
    tft.print(p.x);
    tft.setCursor(100, 180);
    tft.print("Y = ");
    tft.print(p.y);
    //Serial.print(", x = ");
    //Serial.print(p.x);
    //Serial.print(", y = ");
    //Serial.println(p.y);
		*/
  } else {
    if (wastouched) {
			/*
      tft.fillScreen(ILI9341_BLACK);
      tft.setTextColor(ILI9341_RED);
      tft.setFont(Arial_48);
      tft.setCursor(120, 50);
      tft.print("No");
      tft.setCursor(80, 120);
      tft.print("Touch");
      tft.setFont(Arial_24);
      tft.setCursor(100, 180);
      tft.print("Nr = ");
      tft.print(nr);
			*/
    }
    //Serial.println("no touch");
  }
  wastouched = istouched;
  //delay(100);
#endif

#ifdef USE_TOUCHSCREEN
	// if text1-4 are used, only allow update of screen every once it a while. do not let it
	// block other more-important processes by spamming the screen with updates.
	if (next_oled_update_ms<millis()){
		if (text1!=""){
			showtext(1, text1, false);
			text1="";
		}
		if (text2!=""){
			showtext(2, text2, false);
			text2="";
		}
		if (text3!=""){
			showtext(3, text3, false);
			text3="";
		}
		if (text4!=""){
			showtext(4, text4, false);
			text4="";
		}

		// waveform boxes
		// wf1
		if (disp_osc1_wf_select!=osc1_wf_select){
			tft.drawRect(0, 207, 32, 32, ILI9341_YELLOW);
			if (osc1_wf_select==WF_SELECT_STOCK_SQUARE){
				tft.writeRect(1, 208, square.width, square.height, (uint16_t*)(square.pixel_data));
			} else if (osc1_wf_select==WF_SELECT_STOCK_SINE){
				tft.writeRect(1, 208, sine.width, sine.height, (uint16_t*)(sine.pixel_data));
			} else if (osc1_wf_select==WF_SELECT_SAWTOOTH){
				tft.writeRect(1, 208, saw.width, saw.height, (uint16_t*)(saw.pixel_data));
			} else if (osc1_wf_select==WF_SELECT_SQUARE){
				tft.writeRect(1, 208, square.width, square.height, (uint16_t*)(square.pixel_data));
			} else {
				tft.fillRect(1, 208, 30, 30, ILI9341_BLACK);
				tft.setFont(Arial_12);
				tft.setTextColor(ILI9341_WHITE);
				tft.setCursor(2, 215);
				tft.print((String)osc1_wf_select);
			}
#ifdef USE_TOUCHSCREEN
			menu_banner((String)"OSC 1 = " + osc1_wf_select);
#endif
			disp_osc1_wf_select=osc1_wf_select;
		}

		// wf2
		if (disp_osc2_wf_select!=osc2_wf_select){
			tft.drawRect(32, 207, 32, 32, ILI9341_YELLOW);
			if (osc2_wf_select==WF_SELECT_STOCK_SQUARE){
				tft.writeRect(33, 208, square.width, square.height, (uint16_t*)(square.pixel_data));
			} else if (osc2_wf_select==WF_SELECT_STOCK_SINE){
				tft.writeRect(33, 208, sine.width, sine.height, (uint16_t*)(sine.pixel_data));
			} else if (osc2_wf_select==WF_SELECT_SAWTOOTH){
				tft.writeRect(33, 208, saw.width, saw.height, (uint16_t*)(saw.pixel_data));
			} else if (osc2_wf_select==WF_SELECT_SQUARE){
				tft.writeRect(33, 208, square.width, square.height, (uint16_t*)(square.pixel_data));
			} else {
				tft.fillRect(1, 208, 30, 30, ILI9341_BLACK);
				tft.setFont(Arial_12);
				tft.setTextColor(ILI9341_WHITE);
				tft.setCursor(2, 215);
				tft.print((String)osc2_wf_select);
			}
#ifdef USE_TOUCHSCREEN
			menu_banner((String)"OSC 2 = " + osc2_wf_select);
#endif
			disp_osc2_wf_select=osc2_wf_select;
		}

		// wf3
		if (disp_osc3_wf_select!=osc3_wf_select){
			tft.drawRect(64, 207, 32, 32, ILI9341_YELLOW);
			if (osc3_wf_select==WF_SELECT_STOCK_SQUARE){
				tft.writeRect(65, 208, square.width, square.height, (uint16_t*)(square.pixel_data));
			} else if (osc3_wf_select==WF_SELECT_STOCK_SINE){
				tft.writeRect(65, 208, sine.width, sine.height, (uint16_t*)(sine.pixel_data));
			} else if (osc3_wf_select==WF_SELECT_SAWTOOTH){
				tft.writeRect(65, 208, saw.width, saw.height, (uint16_t*)(saw.pixel_data));
			} else if (osc3_wf_select==WF_SELECT_SQUARE){
				tft.writeRect(65, 208, square.width, square.height, (uint16_t*)(square.pixel_data));
			} else {
				tft.fillRect(1, 208, 30, 30, ILI9341_BLACK);
				tft.setFont(Arial_12);
				tft.setTextColor(ILI9341_WHITE);
				tft.setCursor(2, 215);
				tft.print((String)osc3_wf_select);
			}
#ifdef USE_TOUCHSCREEN
			menu_banner((String)"OSC 3 = " + osc3_wf_select);
#endif
			disp_osc3_wf_select=osc3_wf_select;
		}

		// mono/poly box
		if (disp_polyOn!=polyOn){
			if (polyOn){
				tft.drawRect(287, 207, 32, 32, ILI9341_YELLOW);
				tft.fillRect(288, 208, 30, 30, ILI9341_RED);
				tft.setFont(Arial_24_Bold);
				tft.setTextColor(ILI9341_YELLOW);
				tft.setCursor(291, 210);
				tft.print("P");
			} else {
				tft.drawRect(287, 207, 32, 32, ILI9341_RED);
				tft.fillRect(288, 208, 30, 30, ILI9341_YELLOW);
				tft.setFont(Arial_24_Bold);
				tft.setTextColor(ILI9341_RED);
				tft.setCursor(289, 210);
				tft.print("M");
			}
			disp_polyOn=polyOn;
		}

		// notes in use
		// Notes = notes_pressed_now;
		// RGB565 color picker: http://www.barth-dev.de/online/rgb565-color-picker/
		if (notes_pressed_now!=disp_notes_pressed_now){
			tft.drawRect(256, 207, 32, 32, ILI9341_YELLOW);
			tft.fillRect(257, 208, 30, 30, 0xBDF7);
			tft.setFont(Arial_24_Bold);
			tft.setTextColor(ILI9341_BLUE);
			tft.setCursor(264, 210);
			tft.print(notes_pressed_now);
			disp_notes_pressed_now=notes_pressed_now;
		}

		// CC changes
		if (CC_display!=""){
			tft.drawRect(96, 207, 96, 32, ILI9341_YELLOW);
			tft.fillRect(97, 208, 94, 30, ILI9341_BLACK);
			tft.setFont(Arial_12);
			tft.setTextColor(ILI9341_WHITE);
			tft.setCursor(99, 215);
			tft.print(CC_display);
			CC_display="";
		}

		// patch number
		if (patch_display!=""){
			tft.drawRect(192, 207, 64, 32, ILI9341_YELLOW);
			tft.fillRect(193, 208, 62, 30, ILI9341_BLACK);
			tft.setFont(Arial_12);
			tft.setTextColor(ILI9341_WHITE);
			tft.setCursor(195, 215);
			tft.print(patch_display);
			patch_display="";
		}

		next_oled_update_ms=millis()+50;
	}
#endif

	if (first_init){
		patch_number=0;
		load_program();

		// this magic sequence of events seems to work will with PT8211 to prevent its buzz when
		// initially powered up

		// first turn master output volume to 0
		for (uint8_t i=0; i<4; ++i) {
			mixerL.gain(i,0);
			mixerR.gain(i,0);
		}

		// turn on one osc
		Oscillator *o=oscs;
		oscOn(*o, 60, 1);
		delay(100);

		// turn off all osc
		allOff();

		// now, turn up the volume
		updatePan();

		// all done, this will never run again
		first_init=false;

#ifdef USE_TOUCHSCREEN
		goto_menu(MENU_MAIN);
#endif
	}
}
