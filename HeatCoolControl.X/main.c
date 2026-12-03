#include <xc.h>
#include <stdint.h>
#include "lcd_x8.h"
#include "my_adc.h"
#include "my_ser.h"

#define MODE_OFF 0u
#define MODE_HEAT 1u
#define MODE_COOL 2u
#define MODE_AUTO 3u
#define BUTTON_RELEASE_SAMPLES 30u

#pragma config OSC = XT
#pragma config FCMEN = OFF
#pragma config IESO = OFF
#pragma config PWRT = ON
#pragma config BOREN = OFF
#pragma config WDT = OFF
#pragma config MCLRE = ON
#pragma config PBADEN = OFF
#pragma config LVP = OFF
#pragma config XINST = OFF
#pragma config STVREN = ON

volatile uint8_t mode = MODE_OFF;
volatile uint8_t hysteresis = 0u;
volatile uint8_t auto_heat = 0u;

static uint16_t requested_duty(uint8_t selected_mode, uint16_t sp,
                               uint16_t room, uint16_t manual,
                               uint8_t hs, uint16_t previous) {
    int16_t error = (int16_t)((int16_t)room * 5 - (int16_t)sp);
    uint32_t duty;

    if (selected_mode == MODE_COOL) {
        return (uint16_t)(((uint32_t)manual * 1000u + 511u) / 1023u);
    }

    if (selected_mode != MODE_AUTO) {
        return 0u;
    }

    if (error > 0) {
        duty = ((uint32_t)error * 10000u + 511u) / 1023u;

        if (duty < 250u) {
            duty = 250u;
        }

        if (duty > 1000u) {
            duty = 1000u;
        }

        return (uint16_t)duty;
    }

    if ((int32_t)error * 100 < -(int32_t)hs * 1023) {
        return 0u;
    }

    return previous;
}

static uint8_t heating_required(uint8_t selected_mode, uint16_t sp,
                                uint16_t room, uint8_t hs) {
    int16_t error = (int16_t)((int16_t)room * 5 - (int16_t)sp);

    return (uint8_t)(
        selected_mode == MODE_AUTO &&
        (int32_t)error * 100 < -(int32_t)hs * 1023
    );
}

static void timer3_reload(void) {
    TMR3H = 0x9Eu;
    TMR3L = 0x58u;
}

void __interrupt() interrupt_handler(void) {
    if (INTCONbits.INT0IE && INTCONbits.INT0IF) {
        INTCONbits.INT0IE = 0;
        INTCONbits.INT0IF = 0;

        hysteresis = (hysteresis == 2u)
            ? 0u
            : (uint8_t)(hysteresis + 1u);
    }

    if (INTCON3bits.INT2IE && INTCON3bits.INT2IF) {
        INTCON3bits.INT2IE = 0;
        INTCON3bits.INT2IF = 0;

        mode = (uint8_t)((mode + 1u) & 3u);
    }

    if (PIE2bits.TMR3IE && PIR2bits.TMR3IF) {
        timer3_reload();
        PIR2bits.TMR3IF = 0;

        if (mode == MODE_AUTO && auto_heat) {
            LATCbits.LATC5 = !LATCbits.LATC5;
        }
    }
}

static uint16_t adc_read(uint8_t channel) {
    ADCON0bits.CHS = channel;
    __delay_us(20);

    return (uint16_t)read_adc_raw_no_lib(channel);
}

static void three_digits(char *text, uint16_t value) {
    text[0] = (char)('0' + value / 100u);
    text[1] = (char)('0' + (value / 10u) % 10u);
    text[2] = (char)('0' + value % 10u);
}

static void temperature_text(char *text, uint16_t tenths) {
    three_digits(text, (uint16_t)(tenths / 10u));

    text[3] = '.';
    text[4] = (char)('0' + tenths % 10u);
}

static void display(uint16_t sp, uint16_t room, uint8_t selected_mode,
                    uint8_t hs, uint16_t duty) {
    static const char names[4][9] = {
        "OFF     ",
        "HEAT    ",
        "COOL    ",
        "AUTOCOOL"
    };

    char rows[4][17] = {
        "RT: 000.0C  H C ",
        "SP: 000.0C  N N ",
        "HS: 0           ",
        "MD:             "
    };

    uint8_t row;
    uint8_t column;

    temperature_text(
        &rows[0][4],
        (uint16_t)(((uint32_t)room * 5000u + 511u) / 1023u)
    );

    temperature_text(
        &rows[1][4],
        (uint16_t)(((uint32_t)sp * 1000u + 511u) / 1023u)
    );

    for (row = 0u; row < 2u; ++row) {
        if (rows[row][4] == '0') {
            rows[row][4] = ' ';

            if (rows[row][5] == '0') {
                rows[row][5] = ' ';
            }
        }
    }

    rows[1][12] = LATCbits.LATC5 ? 'Y' : 'N';
    rows[1][14] = duty > 0u ? 'Y' : 'N';
    rows[2][4] = (char)('0' + hs);

    for (column = 0u; column < 8u; ++column) {
        rows[3][4u + column] = names[selected_mode][column];
    }

    lcd_putc('\f');

    for (row = 0u; row < 4u; ++row) {
        lcd_gotoxy(1u, (uint8_t)(row + 1u));

        for (column = 0u; column < 16u; ++column) {
            lcd_putc(rows[row][column]);
        }
    }
}

static void release_buttons(void) {
    static uint8_t hs_release = 0u;
    static uint8_t mode_release = 0u;

    if (!INTCONbits.INT0IE) {
        hs_release = PORTBbits.RB0
            ? (uint8_t)(hs_release + 1u)
            : 0u;

        if (hs_release >= BUTTON_RELEASE_SAMPLES) {
            hs_release = 0u;
            INTCONbits.INT0IF = 0;
            INTCONbits.INT0IE = 1;
        }
    }

    if (!INTCON3bits.INT2IE) {
        mode_release = PORTBbits.RB2
            ? (uint8_t)(mode_release + 1u)
            : 0u;

        if (mode_release >= BUTTON_RELEASE_SAMPLES) {
            mode_release = 0u;
            INTCON3bits.INT2IF = 0;
            INTCON3bits.INT2IE = 1;
        }
    }
}

static void initialize(void) {
    INTCON = 0u;
    INTCON3 = 0u;
    PIE1 = 0u;
    PIE2 = 0u;

    RCONbits.IPEN = 0;
    OSCCONbits.SCS = 0u;

    CMCON = 7u;
    CVRCON = 0u;

    ADCON1 = 0x0Cu;
    init_adc_no_lib();

    LATA = 0u;
    LATB = 0u;
    LATC = 0u;
    LATD = 0u;
    LATE = 0u;

    TRISA = 0xFFu;
    TRISB = 0xFFu;
    TRISC = 0xDBu;
    TRISD = 0u;
    TRISE = 0u;

    INTCON2bits.RBPU = 0;
    INTCON2bits.INTEDG0 = 0;
    INTCON2bits.INTEDG2 = 0;

    T0CON = 0u;
    T1CON = 0u;

    CCP2CON = 0u;
    ECCP1AS = 0u;
    PWM1CON = 0u;

    CCPR1L = 0u;
    CCP1CON = 0x0Cu;

    PR2 = 249u;
    TMR2 = 0u;
    T2CON = 0x05u;

    mode = MODE_OFF;
    hysteresis = 0u;
    auto_heat = 0u;

    T3CON = 0xB0u;
    timer3_reload();
    PIR2bits.TMR3IF = 0;

    lcd_init();

    INTCONbits.INT0IF = 0;
    INTCON3bits.INT2IF = 0;

    INTCONbits.INT0IE = 1;
    INTCON3bits.INT2IE = 1;
    PIE2bits.TMR3IE = 1;

    T3CONbits.TMR3ON = 1;

    INTCONbits.PEIE = 1;
    INTCONbits.GIE = 1;
}

void main(void) {
    uint16_t sp;
    uint16_t room;
    uint16_t manual;

    uint16_t duty = 0u;
    uint16_t next_duty;

    uint8_t selected_mode;
    uint8_t hs;
    uint8_t heat;

    uint8_t last_mode = MODE_OFF;

    uint8_t display_divider = 100u;
    uint8_t display_mode = 255u;
    uint8_t display_hs = 255u;

    initialize();

    for (;;) {
        sp = adc_read(0u);
        manual = adc_read(1u);
        room = adc_read(2u);

        selected_mode = mode;
        hs = hysteresis;

        next_duty = requested_duty(
            selected_mode,
            sp,
            room,
            manual,
            hs,
            selected_mode == last_mode ? duty : 0u
        );

        heat = heating_required(selected_mode, sp, room, hs);

        INTCONbits.GIE = 0;

        if (selected_mode == mode && hs == hysteresis) {
            if (heat != auto_heat) {
                auto_heat = heat;
                LATCbits.LATC5 = 0;

                T3CONbits.TMR3ON = 0;
                timer3_reload();
                PIR2bits.TMR3IF = 0;
                T3CONbits.TMR3ON = 1;
            }

            if (selected_mode == MODE_HEAT) {
                LATCbits.LATC5 = 1;
            } else if (!heat) {
                LATCbits.LATC5 = 0;
            }

            if (next_duty != duty) {
                CCPR1L = (uint8_t)(next_duty >> 2);

                CCP1CON = (uint8_t)(
                    0x0Cu | ((next_duty & 3u) << 4)
                );
            }

            duty = next_duty;
            last_mode = selected_mode;
        }

        INTCONbits.GIE = 1;

        release_buttons();

        if (selected_mode == mode && hs == hysteresis &&
            (display_divider >= 100u ||
             selected_mode != display_mode ||
             hs != display_hs)) {
            display(sp, room, selected_mode, hs, duty);

            display_divider = 0u;
            display_mode = selected_mode;
            display_hs = hs;
        }

        ++display_divider;
        __delay_ms(1);
    }
}