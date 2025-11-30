#include <stdio.h>
#include "pico/stdlib.h"
#include "hardware/adc.h"
#include "hardware/dma.h"
#include "pico/cyw43_arch.h"

// Biblioteca gerada pela Edge Impulse
#include "edge-impulse-sdk/classifier/ei_run_classifier.h"

// LED RGB – escolha suas GPIOs
#define LED_R 12
#define LED_G 11
#define LED_B 13

// Configurações do ADC
#define AUDIO_ADC 2
#define AUDIO_PIN (26 + AUDIO_ADC)
#define SAMPLE_RATE 16000
#define AUDIO_GAIN 1.0f

// Tamanho do frame de entrada do modelo
#define FRAME_LEN EI_CLASSIFIER_DSP_INPUT_FRAME_SIZE

// Buffer onde o DMA armazena o áudio capturado
static int16_t audio_buffer[FRAME_LEN];
static uint dma_chan;

void leds(bool r, bool g, bool b) {
    gpio_put(LED_R, r);
    gpio_put(LED_G, g);
    gpio_put(LED_B, b);
}

/*
 * Função chamada pelo Edge Impulse para pegar dados do buffer
 */
int audio_get_data(size_t offset, size_t length, float *out_ptr) {
    for (size_t i = 0; i < length; i++) {
        float norm = (audio_buffer[offset + i] - 2048.0f) / 2048.0f;
        norm *= AUDIO_GAIN;

        if (norm > 1.0f) norm = 1.0f;
        if (norm < -1.0f) norm = -1.0f;

        out_ptr[i] = norm;
    }
    return 0;
}

/*
 * Configuração do ADC e DMA
 */
void audio_init_dma() {
    adc_init();
    adc_gpio_init(AUDIO_PIN);
    adc_select_input(AUDIO_ADC);

    float div = 48000000.0f / SAMPLE_RATE;
    adc_set_clkdiv(div);

    adc_fifo_setup(
        true,   // FIFO ligado
        true,   // DMA requisitado
        1,
        false,
        false
    );

    dma_chan = dma_claim_unused_channel(true);
    dma_channel_config cfg = dma_channel_get_default_config(dma_chan);

    channel_config_set_transfer_data_size(&cfg, DMA_SIZE_16);
    channel_config_set_read_increment(&cfg, false);
    channel_config_set_write_increment(&cfg, true);
    channel_config_set_dreq(&cfg, DREQ_ADC);

    dma_channel_configure(
        dma_chan,
        &cfg,
        audio_buffer,
        &adc_hw->fifo,
        FRAME_LEN,
        false
    );
}

void start_audio_capture() {
    adc_fifo_drain();
    dma_channel_set_write_addr(dma_chan, audio_buffer, false);
    dma_channel_set_trans_count(dma_chan, FRAME_LEN, false);
    adc_run(true);
    dma_channel_start(dma_chan);
}

bool audio_done() {
    if (dma_channel_is_busy(dma_chan)) return false;
    adc_run(false);
    adc_fifo_drain();
    return true;
}

int main() {
    stdio_init_all();

    // LED GPIOs
    gpio_init(LED_R);
    gpio_init(LED_G);
    gpio_init(LED_B);

    gpio_set_dir(LED_R, true);
    gpio_set_dir(LED_G, true);
    gpio_set_dir(LED_B, true);

    cyw43_arch_init();

    printf("Inicializando captura de áudio...\n");
    audio_init_dma();

    while (true) {

        start_audio_capture();

        while (!audio_done()) {
            sleep_ms(5);
        }

        // Cria o sinal para o Edge Impulse
        signal_t signal;
        signal.total_length = FRAME_LEN;
        signal.get_data = audio_get_data;

        ei_impulse_result_t result;
        EI_IMPULSE_ERROR r = run_classifier(&signal, &result, false);

        if (r != EI_IMPULSE_OK) {
            printf("Erro ao rodar classificador: %d\n", r);
            continue;
        }

        printf("\n===== RESULTADO =====\n");

        float best = 0;
        const char* best_label = "";

        for (size_t i = 0; i < EI_CLASSIFIER_LABEL_COUNT; i++) {
            float v = result.classification[i].value;
            printf("%s : %.2f\n", result.classification[i].label, v);

            if (v > best) {
                best = v;
                best_label = result.classification[i].label;
            }
        }

        // EXEMPLO: LED por classe (altere para suas classes)
        if (strcmp(best_label, "embarca") == 0) {
            leds(0,1,0);
        }
        else if (strcmp(best_label, "tech") == 0) {
            leds(1,0,0);
        }
        else if (strcmp(best_label, "unknown") == 0) {
            leds(0,0,1);
        }
        else if (strcmp(best_label, "silence") == 0) {
            leds(0,0,1);
        }

        else {
            leds(0,0,1);
        }

        sleep_ms(100);
    }
}
