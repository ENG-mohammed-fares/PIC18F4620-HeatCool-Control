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
#define OUTPUT_ON    1
#define PIN_AS_OUTPUT 0
#define PIN_AS_INPUT  1

#define PWM_PR2_VALUE            249
#define PWM_T2CON_RUN            0x05
#define PWM_CCP1CON_MODE         0x0C
#define PWM_COUNTS_PER_PERCENT   10U
#define PWM_MAX_PERCENT          100U
#define PWM_LOW_BITS_MASK        0x03
#define PWM_LOW_BITS_SHIFT       4

#define TIMER3_T3CON_STOPPED     0xA0
#define TIMER3_T3CON_RUNNING     0xA1
#define TIMER3_PRELOAD_HIGH      0x3C
#define TIMER3_PRELOAD_LOW       0xB0

#define DIGIT_SELECT_PINS_MASK       0x38
#define DIGIT_SELECT_INACTIVE_LEVEL  0x00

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

#define AUTO_COOL_MIN_PERCENT    25
#define AUTO_COOL_MAX_PERCENT    100
#define HYSTERESIS_STEP_X10      10

#define LCD_DATA_LAT     LATD
#define LCD_DATA_TRIS    TRISD
#define LCD_ENABLE_LAT   LATEbits.LATE1
#define LCD_RS_LAT       LATEbits.LATE2
#define LCD_CONTROL_TRIS_MASK  0x16

#define LCD_RS_COMMAND   0
#define LCD_RS_DATA      1

#define LCD_CMD_FUNCTION_8BIT_2LINE  0x38
#define LCD_CMD_DISPLAY_OFF          0x08
#define LCD_CMD_DISPLAY_ON           0x0C
#define LCD_CMD_ENTRY_INCREMENT      0x06
#define LCD_CMD_CLEAR                0x01
#define LCD_CMD_SET_DDRAM            0x80

#define LCD_ROW0_OFFSET  0x00
#define LCD_ROW1_OFFSET  0x40
#define LCD_ROW2_OFFSET  0x10
#define LCD_ROW3_OFFSET  0x50

#define DISPLAY_BLANK_MS    80
#define DISPLAY_VISIBLE_MS  250

#define BUTTON_SERVICE_SLICE_MS      5
#define BUTTON_RELEASE_STABLE_SLICES 4
#define DISPLAY_BLANK_SLICES         (DISPLAY_BLANK_MS / BUTTON_SERVICE_SLICE_MS)
#define DISPLAY_VISIBLE_SLICES       (DISPLAY_VISIBLE_MS / BUTTON_SERVICE_SLICE_MS)

#define BUTTON_PINS_MASK         0x05
#define BUTTON_INT0_PIN          PORTBbits.RB0
#define BUTTON_INT2_PIN          PORTBbits.RB2
#define INTCON_GLOBAL_ENABLE_MASK 0xC0

#define HYSTERESIS_MAX   2
#define MODE_OFF         0
#define MODE_HEAT        1
#define MODE_COOL        2
#define MODE_AUTO_COOL   3

volatile unsigned int raw_set_point;
volatile unsigned int raw_cooling;
volatile unsigned int raw_temperature;
volatile unsigned int set_point_x10;
volatile unsigned int cooling_percent;
volatile unsigned int room_temperature_x10;
volatile unsigned char applied_cooling_percent;
volatile unsigned char hysteresis_setting;
volatile unsigned char operating_mode;
volatile unsigned char heater_toggle_enable;

static unsigned char int0_release_count;
static unsigned char int2_release_count;
static unsigned char previous_mode;
static unsigned char auto_cooling_percent;

void __interrupt() interrupt_handler(void)
{
    if (INTCONbits.INT0IE && INTCONbits.INT0IF)
    {
        INTCONbits.INT0IE = 0;
        INTCONbits.INT0IF = 0;
        if (hysteresis_setting >= HYSTERESIS_MAX)
        {
            hysteresis_setting = 0;
        }
        else
        {
            hysteresis_setting++;
        }
    }

    if (INTCON3bits.INT2IE && INTCON3bits.INT2IF)
    {
        INTCON3bits.INT2IE = 0;
        INTCON3bits.INT2IF = 0;
        if (operating_mode >= MODE_AUTO_COOL)
        {
            operating_mode = MODE_OFF;
        }
        else
        {
            operating_mode++;
        }
    }

    if (PIE2bits.TMR3IE && PIR2bits.TMR3IF)
    {
        TMR3H = TIMER3_PRELOAD_HIGH;
        TMR3L = TIMER3_PRELOAD_LOW;
        PIR2bits.TMR3IF = 0;
        if (heater_toggle_enable && operating_mode == MODE_AUTO_COOL)
        {
            HEATER_LAT = !HEATER_LAT;
        }
    }
}

static void initialize_outputs(void)
{
    COOLER_LAT = OUTPUT_OFF;
    HEATER_LAT = OUTPUT_OFF;
    HEATER_TRIS = PIN_AS_OUTPUT;
}

static void initialize_digit_selects(void)
{
    LATA = (unsigned char)((LATA & ~DIGIT_SELECT_PINS_MASK) | DIGIT_SELECT_INACTIVE_LEVEL);
    TRISA = TRISA & (unsigned char)~DIGIT_SELECT_PINS_MASK;
}

static void initialize_adc(void)
{
    TRISA = TRISA | ANALOG_INPUT_PINS_MASK;
    CMCON = COMPARATORS_OFF;
    ADCON1 = ADCON1_AN0_TO_AN2_ANALOG;
    ADCON2 = ADCON2_RIGHT_16TAD_FOSC8;
    ADCON0 = ADCON0_ADON_MASK;
}

static void set_cooling_duty(unsigned int percent)
{
    unsigned int duty_counts;

    if (percent > PWM_MAX_PERCENT)
    {
        percent = PWM_MAX_PERCENT;
    }

    duty_counts = percent * PWM_COUNTS_PER_PERCENT;
    CCPR1L = (unsigned char)(duty_counts >> 2);
    CCP1CON = (unsigned char)(PWM_CCP1CON_MODE |
                              ((duty_counts & PWM_LOW_BITS_MASK) << PWM_LOW_BITS_SHIFT));
    applied_cooling_percent = (unsigned char)percent;
}

static void initialize_pwm(void)
{
    COOLER_TRIS = PIN_AS_INPUT;
    COOLER_LAT = OUTPUT_OFF;

    T2CON = 0x00;
    PR2 = PWM_PR2_VALUE;
    TMR2 = 0;
    PIR1bits.TMR2IF = 0;
    PIE1bits.TMR2IE = 0;

    set_cooling_duty(0);
    T2CON = PWM_T2CON_RUN;

    while (!PIR1bits.TMR2IF)
    {
    }
    PIR1bits.TMR2IF = 0;

    COOLER_TRIS = PIN_AS_OUTPUT;
}

static void initialize_timer3(void)
{
    heater_toggle_enable = 0;

    PIE2bits.TMR3IE = 0;
    T3CON = TIMER3_T3CON_STOPPED;
    TMR3H = TIMER3_PRELOAD_HIGH;
    TMR3L = TIMER3_PRELOAD_LOW;
    PIR2bits.TMR3IF = 0;
}

static void enable_timer3(void)
{
    TMR3H = TIMER3_PRELOAD_HIGH;
    TMR3L = TIMER3_PRELOAD_LOW;
    PIR2bits.TMR3IF = 0;
    PIE2bits.TMR3IE = 1;
    T3CON = TIMER3_T3CON_RUNNING;
}

static void set_heater_output(unsigned char level)
{
    if (HEATER_LAT != level)
    {
        HEATER_LAT = level;
    }
}

static void stop_heater(void)
{
    heater_toggle_enable = 0;
    set_heater_output(OUTPUT_OFF);
}

static void set_cooling_target(unsigned int target_percent)
{
    if (target_percent == applied_cooling_percent)
    {
        return;
    }

    set_cooling_duty(target_percent);

    if (target_percent == 0)
    {
        PIR1bits.TMR2IF = 0;
        while (!PIR1bits.TMR2IF)
        {
        }
    }
}

static void apply_auto_cool(void)
{
    int room_x10 = (int)room_temperature_x10;
    int set_x10 = (int)set_point_x10;
    int cool_error_x10 = room_x10 - set_x10;
    int heat_threshold_x10 = set_x10 - (int)hysteresis_setting * HYSTERESIS_STEP_X10;

    if (cool_error_x10 > 0)
    {
        stop_heater();
        if (cool_error_x10 < AUTO_COOL_MIN_PERCENT)
        {
            auto_cooling_percent = AUTO_COOL_MIN_PERCENT;
        }
        else if (cool_error_x10 > AUTO_COOL_MAX_PERCENT)
        {
            auto_cooling_percent = AUTO_COOL_MAX_PERCENT;
        }
        else
        {
            auto_cooling_percent = (unsigned char)cool_error_x10;
        }
        set_cooling_target(auto_cooling_percent);
    }
    else if (room_x10 < heat_threshold_x10)
    {
        auto_cooling_percent = 0;
        set_cooling_target(0);
        if (!heater_toggle_enable)
        {
            set_heater_output(OUTPUT_OFF);
            heater_toggle_enable = 1;
        }
    }
    else
    {
        stop_heater();
        set_cooling_target(auto_cooling_percent);
    }
}

static unsigned char apply_operating_mode(void)
{
    unsigned char mode = operating_mode;

    if (mode == MODE_AUTO_COOL)
    {
        if (previous_mode != MODE_AUTO_COOL)
        {
            auto_cooling_percent = 0;
        }
        apply_auto_cool();
    }
    else if (mode == MODE_HEAT)
    {
        heater_toggle_enable = 0;
        set_cooling_target(0);
        set_heater_output(OUTPUT_ON);
    }
    else
    {
        stop_heater();
        if (mode == MODE_COOL)
        {
            set_cooling_target(cooling_percent);
        }
        else
        {
            set_cooling_target(0);
        }
    }

    previous_mode = mode;
    return mode;
}

static void initialize_buttons(void)
{
    hysteresis_setting = 0;
    operating_mode = MODE_OFF;
    previous_mode = MODE_OFF;
    auto_cooling_percent = 0;
    int0_release_count = 0;
    int2_release_count = 0;

    RCONbits.IPEN = 0;
    TRISB = TRISB | BUTTON_PINS_MASK;
    INTCON2bits.INTEDG0 = 0;
    INTCON2bits.INTEDG2 = 0;
    INTCONbits.INT0IE = 0;
    INTCON3bits.INT2IE = 0;
    INTCONbits.INT0IF = 0;
    INTCON3bits.INT2IF = 0;
}

static void enable_button_interrupts(void)
{
    INTCONbits.INT0IF = 0;
    INTCON3bits.INT2IF = 0;
    INTCONbits.INT0IE = 1;
    INTCON3bits.INT2IE = 1;
    INTCON = INTCON | INTCON_GLOBAL_ENABLE_MASK;
}

static void service_button_rearm(void)
{
    if (!INTCONbits.INT0IE)
    {
        if (BUTTON_INT0_PIN)
        {
            int0_release_count++;
            if (int0_release_count >= BUTTON_RELEASE_STABLE_SLICES)
            {
                int0_release_count = 0;
                INTCONbits.INT0IF = 0;
                INTCONbits.INT0IE = 1;
            }
        }
        else
        {
            int0_release_count = 0;
        }
    }

    if (!INTCON3bits.INT2IE)
    {
        if (BUTTON_INT2_PIN)
        {
            int2_release_count++;
            if (int2_release_count >= BUTTON_RELEASE_STABLE_SLICES)
            {
                int2_release_count = 0;
                INTCON3bits.INT2IF = 0;
                INTCON3bits.INT2IE = 1;
            }
        }
        else
        {
            int2_release_count = 0;
        }
    }
}

static void wait_with_button_service(unsigned char slices)
{
    while (slices > 0)
    {
        __delay_ms(BUTTON_SERVICE_SLICE_MS);
        service_button_rearm();
        apply_operating_mode();
        slices--;
    }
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

static void lcd_send_byte(unsigned char register_select, unsigned char value)
{
    LCD_RS_LAT = register_select;
    LCD_DATA_LAT = value;
    LCD_ENABLE_LAT = 1;
    __delay_us(2);
    LCD_ENABLE_LAT = 0;
    LCD_DATA_LAT = 0x00;
    __delay_us(50);
}

static void lcd_write_command(unsigned char command)
{
    lcd_send_byte(LCD_RS_COMMAND, command);
}

static void lcd_write_char(char character)
{
    lcd_send_byte(LCD_RS_DATA, (unsigned char)character);
}

static void lcd_write_string(const char *text)
{
    while (*text != '\0')
    {
        lcd_write_char(*text);
        text++;
    }
}

static void lcd_set_cursor(unsigned char row, unsigned char column)
{
    static const unsigned char row_offsets[4] =
    {
        LCD_ROW0_OFFSET, LCD_ROW1_OFFSET, LCD_ROW2_OFFSET, LCD_ROW3_OFFSET
    };

    lcd_write_command((unsigned char)(LCD_CMD_SET_DDRAM | (row_offsets[row] + column)));
}

static void lcd_clear(void)
{
    lcd_write_command(LCD_CMD_CLEAR);
    __delay_ms(2);
}

static void initialize_lcd(void)
{
    LCD_ENABLE_LAT = 0;
    LCD_RS_LAT = LCD_RS_COMMAND;
    LCD_DATA_LAT = 0x00;
    TRISE = TRISE & (unsigned char)~LCD_CONTROL_TRIS_MASK;
    LCD_DATA_TRIS = 0x00;

    __delay_ms(40);
    lcd_write_command(LCD_CMD_FUNCTION_8BIT_2LINE);
    __delay_ms(5);
    lcd_write_command(LCD_CMD_FUNCTION_8BIT_2LINE);
    __delay_ms(1);
    lcd_write_command(LCD_CMD_FUNCTION_8BIT_2LINE);
    __delay_ms(1);
    lcd_write_command(LCD_CMD_FUNCTION_8BIT_2LINE);
    lcd_write_command(LCD_CMD_DISPLAY_OFF);
    lcd_clear();
    lcd_write_command(LCD_CMD_ENTRY_INCREMENT);
    lcd_write_command(LCD_CMD_DISPLAY_ON);
}

static void lcd_write_tenths(unsigned int value_x10)
{
    unsigned int whole = value_x10 / 10;

    lcd_write_char(' ');
    lcd_write_char(whole >= 100 ? (char)('0' + whole / 100) : ' ');
    lcd_write_char(whole >= 10 ? (char)('0' + (whole / 10) % 10) : ' ');
    lcd_write_char((char)('0' + whole % 10));
    lcd_write_char('.');
    lcd_write_char((char)('0' + value_x10 % 10));
}

static char status_character(unsigned char output_level)
{
    return output_level ? 'Y' : 'N';
}

static const char *mode_text(unsigned char mode)
{
    switch (mode)
    {
        case MODE_HEAT:
            return "MD: HEAT        ";
        case MODE_COOL:
            return "MD: COOL        ";
        case MODE_AUTO_COOL:
            return "MD: AUTO COOL   ";
        default:
            return "MD: OFF         ";
    }
}

static void update_display(unsigned int room_x10, unsigned int set_x10,
                           unsigned char hysteresis, unsigned char mode)
{
    lcd_set_cursor(0, 0);
    lcd_write_string("RT:");
    lcd_write_tenths(room_x10);
    lcd_write_string("C   H C");

    lcd_set_cursor(1, 0);
    lcd_write_string("SP:");
    lcd_write_tenths(set_x10);
    lcd_write_string("C   ");
    lcd_write_char(status_character(HEATER_LAT));
    lcd_write_char(' ');
    lcd_write_char(status_character(applied_cooling_percent > 0));

    lcd_set_cursor(2, 0);
    lcd_write_string("HS : ");
    lcd_write_char((char)('0' + hysteresis));
    lcd_write_string("          ");

    lcd_set_cursor(3, 0);
    lcd_write_string(mode_text(mode));
}

void main(void)
{
    unsigned char displayed_mode;

    initialize_outputs();
    initialize_digit_selects();
    initialize_adc();
    initialize_pwm();
    initialize_timer3();
    initialize_buttons();
    initialize_lcd();
    enable_timer3();
    enable_button_interrupts();

    while (1)
    {
        raw_set_point = read_adc_channel(ADC_CHANNEL_SET_POINT);
        raw_cooling = read_adc_channel(ADC_CHANNEL_COOLING);
        raw_temperature = read_adc_channel(ADC_CHANNEL_TEMPERATURE);

        set_point_x10 = scale_adc_result(raw_set_point, SET_POINT_FULL_SCALE_X10);
        cooling_percent = scale_adc_result(raw_cooling, COOLING_FULL_SCALE_PERCENT);
        room_temperature_x10 = scale_adc_result(raw_temperature, TEMPERATURE_FULL_SCALE_X10);

        lcd_clear();
        wait_with_button_service(DISPLAY_BLANK_SLICES);
        displayed_mode = apply_operating_mode();
        update_display(room_temperature_x10, set_point_x10, hysteresis_setting, displayed_mode);
        wait_with_button_service(DISPLAY_VISIBLE_SLICES);
    }
}