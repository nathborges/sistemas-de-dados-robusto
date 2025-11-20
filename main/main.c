#include <stdio.h>
#include <string.h>
#include <stdint.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"

#include "esp_system.h"
#include "esp_event.h"
#include "esp_wifi.h"
#include "esp_netif.h"
#include "nvs_flash.h"

#define PERIODO_MON 3000
#define MAX_RECON 5

typedef struct {
    char ssid[33];
    uint8_t bssid[6];
} evento_t;

static QueueHandle_t fila;
static SemaphoreHandle_t sem_recon;
static SemaphoreHandle_t sem_lista;

/* 5 redes seguras (exigência do trabalho) */
static const char *redes_ok[] = {
    "Coraline",
    "Rede2",
    "Rede3",
    "Rede4",
    "Rede5"
};
static const int qtd_ok = 5;

/* rede que o ESP vai tentar conectar */
static const char *ssid_padrao = "Coraline";
static const char *senha_padrao = "nathi1108";

static bool rede_valida(const char *ssid)
{
    if (!ssid) return false;

    xSemaphoreTake(sem_lista, portMAX_DELAY);
    bool achou = false;
    for (int i = 0; i < qtd_ok; i++) {
        if (strcmp(ssid, redes_ok[i]) == 0) {
            achou = true;
            break;
        }
    }
    xSemaphoreGive(sem_lista);
    return achou;
}

static bool pegar_info(char *ssid_out, size_t tam, uint8_t bssid_out[6])
{
    wifi_ap_record_t r;

    if (esp_wifi_sta_get_ap_info(&r) == ESP_OK) {
        strncpy(ssid_out, (char *)r.ssid, tam - 1);
        ssid_out[tam-1] = 0;
        memcpy(bssid_out, r.bssid, 6);
        return true;
    }

    ssid_out[0] = 0;
    return false;
}

static void t_wifi(void *arg)
{
    esp_netif_init();
    esp_event_loop_create_default();
    esp_netif_create_default_wifi_sta();

    wifi_init_config_t cfg = WIFI_INIT_CONFIG_DEFAULT();
    esp_wifi_init(&cfg);
    esp_wifi_set_mode(WIFI_MODE_STA);

    wifi_config_t wc = {0};
    strncpy((char*)wc.sta.ssid, ssid_padrao, sizeof(wc.sta.ssid)-1);
    strncpy((char*)wc.sta.password, senha_padrao, sizeof(wc.sta.password)-1);

    esp_wifi_set_config(ESP_IF_WIFI_STA, &wc);
    esp_wifi_start();
    esp_wifi_connect();

    for (;;) {
        if (xSemaphoreTake(sem_recon, portMAX_DELAY) == pdTRUE) {
            int i = 0;
            while (i < MAX_RECON) {
                printf("[wifi] tentando reconectar... (%d)\n", i+1);
                esp_wifi_disconnect();
                vTaskDelay(400 / portTICK_PERIOD_MS);
                esp_wifi_connect();
                vTaskDelay(1000 / portTICK_PERIOD_MS);

                char s[33];
                uint8_t b[6];
                if (pegar_info(s, sizeof(s), b) && rede_valida(s)) {
                    printf("[wifi] voltou pra rede certa: %s\n", s);
                    break;
                }
                i++;
            }

            if (i >= MAX_RECON) {
                printf("[wifi] sem sucesso, reiniciando...\n");
                esp_restart();
            }
        }
    }
}

static void t_monitor(void *arg)
{
    for (;;) {
        char s[33];
        uint8_t b[6];

        if (pegar_info(s, sizeof(s), b)) {
            if (rede_valida(s)) {
                printf("[mon] conectado em: %s\n", s);
            } else {
                printf("[mon] rede estranha detectada: %s\n", s);

                evento_t ev;
                strncpy(ev.ssid, s, 32);
                ev.ssid[32] = 0;
                memcpy(ev.bssid, b, 6);

                xQueueSend(fila, &ev, 0);
                xSemaphoreGive(sem_recon);
            }
        } else {
            printf("[mon] não está conectado\n");
        }

        vTaskDelay(PERIODO_MON / portTICK_PERIOD_MS);
    }
}

/* tarefa alerta */
static void t_alerta(void *arg)
{
    evento_t ev;

    for (;;) {
        if (xQueueReceive(fila, &ev, portMAX_DELAY) == pdTRUE) {
            printf("[alerta] rede não permitida: %s\n", ev.ssid);
        }
    }
}

void app_main(void)
{
    nvs_flash_init();

    printf("Sistema iniciado\n");

    fila = xQueueCreate(6, sizeof(evento_t));
    sem_recon = xSemaphoreCreateBinary();
    sem_lista = xSemaphoreCreateMutex();

    xTaskCreate(t_wifi, "wifi", 4096, NULL, 5, NULL);
    xTaskCreate(t_monitor, "monitor", 3072, NULL, 4, NULL);
    xTaskCreate(t_alerta, "alerta", 2048, NULL, 3, NULL);
}
