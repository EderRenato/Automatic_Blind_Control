// Controle Perrsiana
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/i2c.h"
#include "hardware/pwm.h"
#include "hardware/timer.h"
#include "hardware/irq.h"
#include "lib/ssd1306.h"
#include "lib/font.h"

// ============= DEFINIÇÕES DO SISTEMA =============
#define I2C_PORT i2c1
#define I2C_SDA 14
#define I2C_SCL 15
#define OLED_ADDR 0x3C

// ============= DEFINIÇÕES DO SERVO =============
#define SERVO_PIN       8
#define PULSE_STOP      1500    // Parado
#define PULSE_CW_SLOW   1550    // Horário devagar
#define PULSE_CW_MED    1580    // Horário médio  
#define PULSE_CW_FAST   1600    // Horário rápido
#define PULSE_CCW_SLOW  1450    // Anti-horário devagar
#define PULSE_CCW_MED   1420    // Anti-horário médio
#define PULSE_CCW_FAST  1400    // Anti-horário rápido

// ============= DEFINIÇÕES DO LED RGB =============
#define RED_PIN         11
#define GREEN_PIN       12
#define BLUE_PIN        13

// ============= DEFINIÇÕES DO LDR =============
#define LDR_PIN         28      // ADC0
#define LDR_ADC_INPUT   2       // ADC input 2
#define LDR_THRESHOLD_OPEN  2500  // Valor ADC para abrir (muita luz)
#define LDR_THRESHOLD_CLOSE 800  // Valor ADC para fechar (pouca luz)
#define LDR_HYSTERESIS      300   // Histerese para evitar oscilação

// ============= DEFINIÇÕES DO BOTÃO =============
#define BUTTON_PIN      5       // Botão para controlar velocidade
#define DEBOUNCE_MS     250000  // Tempo de debounce em microsegundos

// ============= ENUMS E ESTRUTURAS =============
typedef enum {
    BLIND_OPENING,
    BLIND_CLOSING, 
    BLIND_STOPPED,
    BLIND_OPEN,
    BLIND_CLOSED
} blind_state_t;

typedef enum {
    SPEED_SLOW = 0,
    SPEED_MEDIUM,
    SPEED_FAST,
    SPEED_MAX
} speed_mode_t;

typedef enum {
    MODE_AUTO,
    MODE_MANUAL
} control_mode_t;

typedef enum {
    COLOR_OFF,
    COLOR_RED,
    COLOR_GREEN,
    COLOR_BLUE
} led_color_t;

typedef struct {
    blind_state_t state;
    speed_mode_t speed;
    control_mode_t mode;
    uint16_t light_level;
    uint8_t position;        // 0 = fechado, 100 = aberto
    uint32_t last_update;
    uint16_t servo_pulse;
    bool update_display;
    bool button_pressed;
} system_state_t;

// ============= VARIÁVEIS GLOBAIS =============
static system_state_t sys = {
    .state = BLIND_STOPPED,
    .speed = SPEED_SLOW,
    .mode = MODE_AUTO,
    .light_level = 0,
    .position = 50,
    .last_update = 0,
    .servo_pulse = PULSE_STOP,
    .update_display = true,
    .button_pressed = false
};

static ssd1306_t disp;
static uint servo_slice;
static absolute_time_t last_interrupt_time = 0;
static const char* speed_names[] = {"Lenta", "Media", "Rapida"};
static const char* state_names[] = {"Abrindo", "Fechando", "Parada", "Aberta", "Fechada"};

// ============= FUNÇÕES DO LED RGB =============
void led_init() {
    gpio_init(RED_PIN);
    gpio_init(GREEN_PIN);
    gpio_init(BLUE_PIN);
    gpio_set_dir(RED_PIN, GPIO_OUT);
    gpio_set_dir(GREEN_PIN, GPIO_OUT);
    gpio_set_dir(BLUE_PIN, GPIO_OUT);
    
    // Desliga todos os LEDs inicialmente
    gpio_put(RED_PIN, 0);
    gpio_put(GREEN_PIN, 0);
    gpio_put(BLUE_PIN, 0);
}

void led_set_color(led_color_t color) {
    // Desliga todos os LEDs primeiro
    gpio_put(RED_PIN, 0);
    gpio_put(GREEN_PIN, 0);
    gpio_put(BLUE_PIN, 0);
    
    // Liga apenas a cor selecionada
    switch(color) {
        case COLOR_RED:
            gpio_put(RED_PIN, 1);
            break;
        case COLOR_GREEN:
            gpio_put(GREEN_PIN, 1);
            break;
        case COLOR_BLUE:
            gpio_put(BLUE_PIN, 1);
            break;
        case COLOR_OFF:
        default:
            break;
    }
}

// ============= FUNÇÕES DO SERVO =============
void servo_init() {
    gpio_set_function(SERVO_PIN, GPIO_FUNC_PWM);
    servo_slice = pwm_gpio_to_slice_num(SERVO_PIN);
    
    pwm_config config = pwm_get_default_config();
    pwm_config_set_clkdiv(&config, 125.0f);  // 125MHz / 125 = 1MHz
    pwm_config_set_wrap(&config, 19999);     // 1MHz / 20000 = 50Hz
    
    pwm_init(servo_slice, &config, true);
}

void servo_set_pulse(uint16_t pulse) {
    pwm_set_gpio_level(SERVO_PIN, pulse);
    sys.servo_pulse = pulse;
}

uint16_t get_speed_pulse(speed_mode_t speed, bool clockwise) {
    if (clockwise) {
        switch(speed) {
            case SPEED_SLOW:   return PULSE_CW_SLOW;
            case SPEED_MEDIUM: return PULSE_CW_MED;
            case SPEED_FAST:   return PULSE_CW_FAST;
            default:           return PULSE_STOP;
        }
    } else {
        switch(speed) {
            case SPEED_SLOW:   return PULSE_CCW_SLOW;
            case SPEED_MEDIUM: return PULSE_CCW_MED;
            case SPEED_FAST:   return PULSE_CCW_FAST;
            default:           return PULSE_STOP;
        }
    }
}

// ============= FUNÇÕES DO LDR =============
void ldr_init() {
    adc_init();
    adc_gpio_init(LDR_PIN);
}

uint16_t ldr_read_average() {
    adc_select_input(LDR_ADC_INPUT);
    
    float soma = 0.0f;
    for (int i = 0; i < 100; i++) {
        soma += adc_read();
        sleep_ms(1);
    }
    return (uint16_t)(soma / 100.0f);
}

// ============= FUNÇÕES DO DISPLAY =============
void display_init() {
    // Inicialização do I2C usando 400KHz
    i2c_init(I2C_PORT, 400 * 1000);
    
    gpio_set_function(I2C_SDA, GPIO_FUNC_I2C);
    gpio_set_function(I2C_SCL, GPIO_FUNC_I2C);
    gpio_pull_up(I2C_SDA);
    gpio_pull_up(I2C_SCL);
    
    // Inicializa a estrutura do display
    ssd1306_init(&disp, WIDTH, HEIGHT, false, OLED_ADDR, I2C_PORT);
    ssd1306_config(&disp);
    
    // Limpa o display
    ssd1306_fill(&disp, false);
    ssd1306_send_data(&disp);
}

void draw_progress_bar(int x, int y, int width, int height, int value, int max) {
    // Desenha contorno da barra
    ssd1306_rect(&disp, x, y, x + width, y + height, true, false);
    
    // Calcula e desenha o preenchimento
    int fill_width = (value * (width - 2)) / max;
    if (fill_width > 0) {
        ssd1306_rect(&disp, x + 1, y + 1, x + 1 + fill_width, y + height - 1, true, true);
    }
}
void display_update() {
    // Limpa completamente o buffer do display
    ssd1306_fill(&disp, false);
    
    // Prepara e exibe o valor do LDR
    char ldr_str[20];
    sprintf(ldr_str, "Luz: %d", sys.light_level);
    ssd1306_draw_string(&disp, ldr_str, 5, 10);
    
    // Verifica o estado da persiana
    if (sys.state == BLIND_OPENING) {
        // Se estiver abrindo, escreve "Abrindo..."
        ssd1306_draw_string(&disp, "Abrindo...", 5, 30);
    } 
    else if (sys.state == BLIND_CLOSING) {
        // Se estiver fechando, escreve "Fechando..."
        ssd1306_draw_string(&disp, "Fechando...", 5, 30);
    }
    else if (sys.state == BLIND_OPEN) {
        // Se estiver totalmente aberta, escreve "Aberta"
        ssd1306_draw_string(&disp, "Aberta", 5, 30);
    }
    else if (sys.state == BLIND_CLOSED) {
        // Se estiver totalmente fechada, escreve "Fechada"
        ssd1306_draw_string(&disp, "Fechada", 5, 30);
    }
    
    // Envia os dados do buffer para o display
    ssd1306_send_data(&disp);
}

// ============= INTERRUPÇÃO DO BOTÃO =============
void gpio_irq_handler(uint gpio, uint32_t events) {
    absolute_time_t now = get_absolute_time();
    int64_t diff = absolute_time_diff_us(last_interrupt_time, now);
    
    // Implementa debounce
    if (diff < DEBOUNCE_MS) return;
    last_interrupt_time = now;
    
    if (gpio == BUTTON_PIN) {
        // Marca que o botão foi pressionado
        sys.button_pressed = true;
    }
}

void button_init() {
    // Configuração do botão de velocidade
    gpio_init(BUTTON_PIN);
    gpio_set_dir(BUTTON_PIN, GPIO_IN);
    gpio_pull_up(BUTTON_PIN);
    
    // Configuração da interrupção
    gpio_set_irq_enabled(BUTTON_PIN, GPIO_IRQ_EDGE_FALL, true);
    gpio_set_irq_callback(gpio_irq_handler);
    irq_set_enabled(IO_IRQ_BANK0, true);
}

void handle_button_press() {
    if (sys.button_pressed) {
        sys.button_pressed = false;
        
        // Alterna velocidade
        sys.speed = (sys.speed + 1) % SPEED_MAX;
        
        // Se persiana em movimento, atualiza velocidade imediatamente
        if (sys.state == BLIND_OPENING) {
            servo_set_pulse(get_speed_pulse(sys.speed, true));
        } else if (sys.state == BLIND_CLOSING) {
            servo_set_pulse(get_speed_pulse(sys.speed, false));
        }
        
        sys.update_display = true;
        printf("Velocidade alterada para: %s\n", speed_names[sys.speed]);
    }
}

// ============= LÓGICA DE CONTROLE =============
void update_blind_state() {
    // Lê nível de luz com média
    sys.light_level = ldr_read_average();
    
    // Controle automático baseado na luz
    if (sys.mode == MODE_AUTO) {
        // Verifica se deve abrir (muita luz)
        if (sys.light_level > (LDR_THRESHOLD_OPEN + LDR_HYSTERESIS) && 
            sys.state != BLIND_OPENING && 
            sys.position < 100) {
            sys.state = BLIND_OPENING;
            servo_set_pulse(get_speed_pulse(sys.speed, true));
            printf("Abrindo persiana - Luz: %d\n", sys.light_level);
        }
        // Verifica se deve fechar (pouca luz)
        else if (sys.light_level < (LDR_THRESHOLD_CLOSE - LDR_HYSTERESIS) && 
                 sys.state != BLIND_CLOSING && 
                 sys.position > 0) {
            sys.state = BLIND_CLOSING;
            servo_set_pulse(get_speed_pulse(sys.speed, false));
            printf("Fechando persiana - Luz: %d\n", sys.light_level);
        }
    }
    
    // Simula movimento
    static uint32_t last_position_update = 0;
    uint32_t now = to_ms_since_boot(get_absolute_time());
    
    if (now - last_position_update > 500) {  // Atualiza posição a cada 500ms
        last_position_update = now;
        
        if (sys.state == BLIND_OPENING) {
            sys.position += (sys.speed + 1) * 5;
            if (sys.position >= 100) {
                sys.position = 100;
                sys.state = BLIND_OPEN;
                servo_set_pulse(PULSE_STOP);
                printf("Persiana totalmente aberta\n");
            }
            sys.update_display = true;
        }
        else if (sys.state == BLIND_CLOSING) {
            if (sys.position > (sys.speed + 1) * 5) {
                sys.position -= (sys.speed + 1) * 5;
            } else {
                sys.position = 0;
            }
            
            if (sys.position == 0) {
                sys.state = BLIND_CLOSED;
                servo_set_pulse(PULSE_STOP);
                printf("Persiana totalmente fechada\n");
            }
            sys.update_display = true;
        }
    }
    
    // Atualiza LED baseado no estado
    switch(sys.state) {
        case BLIND_OPEN:
            led_set_color(COLOR_GREEN);
            break;
        case BLIND_CLOSED:
            led_set_color(COLOR_RED);
            break;
        case BLIND_OPENING:
            led_set_color(COLOR_BLUE);
            break;
        case BLIND_CLOSING:
            led_set_color(COLOR_BLUE);
            break;
        case BLIND_STOPPED:
            led_set_color(COLOR_OFF);
            break;
    }
}

// ============= FUNÇÃO DE TESTE INICIAL =============
void initial_test() {
    printf("Testando LEDs...\n");
    
    // Testa cada cor do LED
    led_set_color(COLOR_RED);
    printf("LED Vermelho\n");
    sleep_ms(500);
    
    led_set_color(COLOR_GREEN);
    printf("LED Verde\n");
    sleep_ms(500);
    
    led_set_color(COLOR_BLUE);
    printf("LED Azul\n");
    sleep_ms(500);
    
    led_set_color(COLOR_OFF);
    printf("LEDs desligados\n");
    
    // Testa servo
    printf("Testando servo...\n");
    servo_set_pulse(PULSE_CW_SLOW);
    sleep_ms(1000);
    servo_set_pulse(PULSE_STOP);
    sleep_ms(500);
    servo_set_pulse(PULSE_CCW_SLOW);
    sleep_ms(1000);
    servo_set_pulse(PULSE_STOP);
    
    printf("Teste inicial concluído!\n\n");
}

// ============= FUNÇÃO PRINCIPAL =============
int main(void) {
    // Inicializa stdio para debug
    stdio_init_all();
    sleep_ms(2000);  // Aguarda inicialização da serial
    
    printf("\n=====================================\n");
    printf("  Controlador de Persiana Automática\n");
    printf("    Embarcatech - Pico SDK C/C++\n");
    printf("=====================================\n\n");
    
    // Inicializa todos os componentes
    printf("Inicializando display OLED...\n");
    display_init();
    
    printf("Inicializando LED RGB...\n");
    led_init();
    
    printf("Inicializando servo motor...\n");
    servo_init();
    servo_set_pulse(PULSE_STOP);
    
    printf("Inicializando sensor LDR...\n");
    ldr_init();
    
    printf("Inicializando botão de controle...\n");
    button_init();
    
    // Mensagem inicial no display
    ssd1306_fill(&disp, false);
    ssd1306_rect(&disp, 10, 15, 110, 48, true, false);
    ssd1306_draw_string(&disp, "EMBARCATECH", 30, 20);
    ssd1306_draw_string(&disp, "Persiana", 40, 30);
    ssd1306_draw_string(&disp, "Automatica", 35, 40);
    ssd1306_send_data(&disp);
    sleep_ms(2000);
    
    // Executa teste inicial dos componentes
    printf("\nExecutando teste inicial...\n");
    initial_test();
    
    printf("Sistema iniciado com sucesso!\n");
    printf("Modo: AUTO\n");
    printf("Velocidade: %s\n", speed_names[sys.speed]);
    printf("Pressione o botão para alterar velocidade\n\n");
    
    // Variáveis de controle de tempo
    uint32_t last_display_update = 0;
    uint32_t last_control_update = 0;
    uint32_t last_debug_print = 0;
    
    // Loop principal
    while (true) {
        uint32_t now = to_ms_since_boot(get_absolute_time());
        
        // Processa botão se pressionado
        handle_button_press();
        
        // Atualiza lógica de controle a cada 100ms
        if (now - last_control_update > 100) {
            last_control_update = now;
            update_blind_state();
        }
        
        // Atualiza display a cada 500ms
        if ((now - last_display_update > 500) || sys.update_display) {
            last_display_update = now;
            sys.update_display = false;
            display_update();
        }
        
        // Debug via serial a cada 5 segundos
        if (now - last_debug_print > 5000) {
            last_debug_print = now;
            printf("Status - Luz: %4d | Pos: %3d%% | Vel: %s | Estado: %s\n", 
                   sys.light_level, 
                   sys.position, 
                   speed_names[sys.speed],
                   state_names[sys.state]);
        }
        
        sleep_ms(10);
    }
    
    return 0;
}