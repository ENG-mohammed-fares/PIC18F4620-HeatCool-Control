#include <xc.h>

#pragma config OSC = XT
#pragma config FCMEN = OFF
#pragma config IESO = OFF
#pragma config PWRT = OFF
#pragma config BOREN = OFF
#pragma config WDT = OFF
#pragma config PBADEN = OFF
#pragma config CCP2MX = PORTC
#pragma config LPT1OSC = OFF
#pragma config MCLRE = ON
#pragma config LVP = OFF
#pragma config STVREN = ON
#pragma config XINST = OFF

#define _XTAL_FREQ 4000000UL

#define HEATER_LAT   LATCbits.LATC5
#define HEATER_TRIS  TRISCbits.TRISC5
#define COOLER_LAT   LATCbits.LATC2
#define COOLER_TRIS  TRISCbits.TRISC2

#define OUTPUT_OFF   0
#define PIN_AS_OUTPUT 0

#define ANALOG_INPUT_PINS_MASK  0x07
#define COMPARATORS_OFF         0x07
#define ADCON1_AN0_TO_AN2_ANALOG 0x0C
#define ADCON2_RIGHT_16TAD_FOSC8 0xB1
#define ADCON0_ADON_MASK        0x01
#define ADCON0_GO_MASK          0x02
#define ADCON0_CHANNEL_SHIFT    2

#define ADC_CHANNEL_SET_POINT   0
#define ADC_CHANNEL_COOLING     1
#define ADC_CHANNEL_TEMPERATURE 2

#define ADC_MAX_COUNT           1023UL
#define SET_POINT_FULL_SCALE_X10     1000U
#define COOLING_FULL_SCALE_PERCENT   100U
#define TEMPERATURE_FULL_SCALE_X10   5000U

volatile unsigned int raw_set_point;
volatile unsigned int raw_cooling;
volatile unsigned int raw_temperature;
volatile unsigned int set_point_x10;
volatile unsigned int cooling_percent;
volatile unsigned int room_temperature_x10;

static void initialize_outputs(void)
{
    CCP1CON = 0x00;

    HEATER_LAT = OUTPUT_OFF;
    COOLER_LAT = OUTPUT_OFF;

    HEATER_TRIS = PIN_AS_OUTPUT;
    COOLER_TRIS = PIN_AS_OUTPUT;
}

static void initialize_adc(void)
{
    TRISA = TRISA | ANALOG_INPUT_PINS_MASK;
    CMCON = COMPARATORS_OFF;
    ADCON1 = ADCON1_AN0_TO_AN2_ANALOG;
    ADCON2 = ADCON2_RIGHT_16TAD_FOSC8;
    ADCON0 = ADCON0_ADON_MASK;
}

static unsigned int read_adc_channel(unsigned char channel)
{
    ADCON0 = (unsigned char)((channel << ADCON0_CHANNEL_SHIFT) | ADCON0_ADON_MASK);
    ADCON0 = ADCON0 | ADCON0_GO_MASK;

    while (ADCON0 & ADCON0_GO_MASK)
    {
    }

    return ADRES;
}

static unsigned int scale_adc_result(unsigned int raw, unsigned int full_scale)
{
    return (unsigned int)(((unsigned long)raw * full_scale + ADC_MAX_COUNT / 2) / ADC_MAX_COUNT);
}

void main(void)
{
    initialize_outputs();
    initialize_adc();

    while (1)
    {
        raw_set_point = read_adc_channel(ADC_CHANNEL_SET_POINT);
        raw_cooling = read_adc_channel(ADC_CHANNEL_COOLING);
        raw_temperature = read_adc_channel(ADC_CHANNEL_TEMPERATURE);

        set_point_x10 = scale_adc_result(raw_set_point, SET_POINT_FULL_SCALE_X10);
        cooling_percent = scale_adc_result(raw_cooling, COOLING_FULL_SCALE_PERCENT);
        room_temperature_x10 = scale_adc_result(raw_temperature, TEMPERATURE_FULL_SCALE_X10);
    }
}