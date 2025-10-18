#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <inttypes.h>
#include <stdbool.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"

#include "esp_system.h"
#include "esp_task_wdt.h"
#include "esp_heap_caps.h"

#define IDENT "{Nathalia Ferreira Borges - RM:88426}"

#define PRIO_GEN   6
#define PRIO_RX    5
#define PRIO_SUP   4

#define STACK_GEN  4096
#define STACK_RX   4096
#define STACK_SUP  4096

#define QUEUE_LEN       10
#define QUEUE_ITEM_SZ   sizeof(int)

#define GEN_PERIOD_MS   150
#define RX_TIMEOUT_MS   1000
#define SUP_PERIOD_MS   1500

#define WDT_TIMEOUT_S   5

#define MS_TO_TICKS(ms) pdMS_TO_TICKS(ms)

static QueueHandle_t q = NULL;
static TaskHandle_t tgen = NULL;
static TaskHandle_t trx  = NULL;
static TaskHandle_t tsup = NULL;

static volatile bool gen_ok = false;
static volatile bool rx_ok  = false;

/* Counters */
static volatile uint32_t sent = 0;
static volatile uint32_t dropped = 0;
static volatile uint32_t tx_count = 0;
static volatile uint32_t missed = 0; /* timeouts */
static volatile uint32_t recreates = 0;

static void gen_task(void *arg)
{
    esp_task_wdt_add(NULL);

    int v = 0;
    for (;;) {
        BaseType_t ok = xQueueSend(q, &v, 0);
        if (ok == pdTRUE) {
            gen_ok = true;
            sent++;
            printf(IDENT " [FILA] Dado enviado com sucesso: %d\n", v);
        } else {
            dropped++;
            printf(IDENT " [FILA] Dado descartado (fila cheia): %d\n", v);
        }
        v++;

        UBaseType_t water = uxTaskGetStackHighWaterMark(NULL);
        if (water < 128) {
            printf(IDENT " [GERADOR] Pilha baixa: %u words\n", (unsigned)water);
        }

        esp_task_wdt_reset();
        vTaskDelay(MS_TO_TICKS(GEN_PERIOD_MS));
    }
}

static void rx_task(void *arg)
{
    esp_task_wdt_add(NULL);

    int consecutive_timeouts = 0;

    for (;;) {
        int rcv = 0;
        if (xQueueReceive(q, &rcv, MS_TO_TICKS(RX_TIMEOUT_MS)) == pdTRUE) {
            consecutive_timeouts = 0;
            rx_ok = true;

            int *tmp = (int *) malloc(sizeof(int));
            if (!tmp) {
                printf(IDENT " [FILA] ERRO: malloc falhou. Encerrando tarefa para tentativa de recuperação.\n");
                rx_ok = false;
                break;
            }
            *tmp = rcv;

            printf(IDENT " [FILA] Dado transmitido com sucesso: %d\n", *tmp);
            tx_count++;

            free(tmp);

        } else {
            consecutive_timeouts++;
            missed++;
            printf(IDENT " [FILA] Timeout de %d ms (contagem=%d)\n", RX_TIMEOUT_MS, consecutive_timeouts);

            if (consecutive_timeouts == 2) {
                printf(IDENT " [FILA] Aviso: múltiplos timeouts.\n");
            } else if (consecutive_timeouts == 3) {
                printf(IDENT " [FILA] Recuperação: resetando fila.\n");
                xQueueReset(q);
            } else if (consecutive_timeouts >= 4) {
                printf(IDENT " [FILA] Falha persistente: finalizando tarefa para supervisor recriar.\n");
                rx_ok = false;
                break;
            }
        }

        size_t free_heap = xPortGetFreeHeapSize();
        size_t min_heap  = xPortGetMinimumEverFreeHeapSize();
        if (free_heap < (20 * 1024)) {
            printf(IDENT " [RECEIVER] Atenção: heap livre baixo = %u bytes (mín %u)\n", (unsigned)free_heap, (unsigned)min_heap);
        }

        esp_task_wdt_reset();
        vTaskDelay(MS_TO_TICKS(50));
    }

    printf(IDENT " [RECEIVER] Tarefa terminada.\n");
    vTaskDelete(NULL);
}

static void sup_task(void *arg)
{
    esp_task_wdt_add(NULL);


    for (;;) {
        vTaskDelay(MS_TO_TICKS(SUP_PERIOD_MS));
        (void)0; /* no heartbeat timestamps in minimal mode */
        printf(IDENT " [SUPERVISOR] Status => GERADOR:%s | RECEIVER:%s\n",
               gen_ok ? "OK" : "ERRO", rx_ok ? "OK" : "ERRO");

        if (tgen == NULL || !gen_ok) {
            printf(IDENT " [SUPERVISOR] Gerador inativo. Recriando...\n");
            if (tgen) { vTaskDelete(tgen); tgen = NULL; }
            xTaskCreatePinnedToCore(gen_task, "gen", STACK_GEN, NULL, PRIO_GEN, &tgen, 1);
            gen_ok = false;
            recreates++;
        }

        if (trx == NULL || !rx_ok) {
            printf(IDENT " [SUPERVISOR] Receptor inativo. Recriando...\n");
            if (trx) { vTaskDelete(trx); trx = NULL; }
            xTaskCreatePinnedToCore(rx_task, "rx", STACK_RX, NULL, PRIO_RX, &trx, 1);
            rx_ok = false;
            recreates++;
        }

    size_t free_heap = xPortGetFreeHeapSize();
    size_t min_heap  = xPortGetMinimumEverFreeHeapSize();
    printf(IDENT " [SUPERVISOR] Heap livre=%u (mín histórico=%u) | sent=%u dropped=%u tx=%u missed=%u recr=%u\n",
           (unsigned)free_heap, (unsigned)min_heap, (unsigned)sent, (unsigned)dropped,
           (unsigned)tx_count, (unsigned)missed, (unsigned)recreates);

        if (min_heap < (8 * 1024)) {
            printf(IDENT " [SUPERVISOR] Heap mínimo crítico. Reiniciando dispositivo agora.\n");
            esp_restart();
        }

        esp_task_wdt_reset();
    }
}

void app_main(void)
{
    printf(IDENT " [BOOT] Inicializando sistema multitarefa...\n");

    esp_task_wdt_init(NULL);

    q = xQueueCreate(QUEUE_LEN, QUEUE_ITEM_SZ);
    if (!q) {
        printf(IDENT " [BOOT] Erro ao criar fila. Reiniciando.\n");
        esp_restart();
    }

    xTaskCreatePinnedToCore(gen_task, "generator", STACK_GEN, NULL, PRIO_GEN, &tgen, 1);
    xTaskCreatePinnedToCore(rx_task,  "receiver",  STACK_RX,  NULL, PRIO_RX,  &trx,  1);
    xTaskCreatePinnedToCore(sup_task, "supervisor", STACK_SUP, NULL, PRIO_SUP, &tsup, 1);

    printf(IDENT " [BOOT] Tarefas criadas. Sistema em operação.\n");
}