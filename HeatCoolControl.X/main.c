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

static void initialize_outputs(void)
{
    ADCON1 = 0x0F;
    CCP1CON = 0x00;

    HEATER_LAT = OUTPUT_OFF;
    COOLER_LAT = OUTPUT_OFF;

    HEATER_TRIS = PIN_AS_OUTPUT;
    COOLER_TRIS = PIN_AS_OUTPUT;
}

void main(void)
{
    initialize_outputs();

    while (1)
    {
    }
}