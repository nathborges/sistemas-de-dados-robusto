# Monitoramento de Redes Seguras no ESP32

Este projeto implementa um sistema de monitoramento e reconexão Wi-Fi utilizando ESP32 e FreeRTOS.  
O objetivo é garantir que o dispositivo permaneça conectado apenas a redes consideradas seguras e consiga se recuperar automaticamente quando cair em alguma rede desconhecida.

## Funcionalidade Geral

O ESP32 se conecta a uma rede padrão definida no código.  
A cada intervalo de tempo, o sistema verifica em qual rede o dispositivo está conectado.  
Se a rede atual não estiver na lista de redes seguras, um alerta é registrado e a tarefa responsável pelo Wi-Fi inicia uma sequência de tentativas de reconexão.  
Caso todas as tentativas falhem, o dispositivo é reiniciado para tentar recuperar o estado normal.

## Arquitetura do Sistema

O projeto é organizado em três tarefas FreeRTOS que trabalham juntas:

### t_wifi
Responsável por iniciar o Wi-Fi, aplicar a configuração padrão e gerenciar o processo de reconexão sempre que o sistema indicar problema.  
Se a reconexão falhar várias vezes seguidas, a tarefa reinicia o ESP32.

### t_monitor
Executada periodicamente para verificar a rede atual.  
Quando identifica uma rede estranha, envia um evento para a fila e sinaliza a tarefa de Wi-Fi para agir.

### t_alerta
Recebe eventos da fila e registra mensagens indicando que o dispositivo se conectou a uma rede não autorizada.

## Comunicação Entre Tarefas

A comunicação é feita usando uma fila (`QueueHandle_t`).  
A tarefa `t_monitor` envia eventos com o SSID e o BSSID da rede detectada, e a tarefa `t_alerta` lê esses eventos.  
Isso garante desacoplamento entre as tarefas e uma comunicação organizada.

## Lista de Redes Seguras

O código mantém uma lista fixa com cinco redes seguras.  
Sempre que o monitor verifica a conexão, ele compara o SSID atual com essa lista.  
O acesso à lista é protegido por um semáforo mutex para evitar problemas de concorrência durante leituras simultâneas.

## Técnicas de Robustez Utilizadas

O projeto aplica algumas práticas que aumentam a confiabilidade do sistema:

### Isolamento por tarefas
Cada parte importante do sistema roda em uma tarefa própria, evitando que uma falha em uma funcionalidade comprometa todo o restante.

### Estratégia de recuperação automática
Se o dispositivo cair em uma rede não permitida, tenta reconectar diversas vezes.  
Quando não consegue, reinicia automaticamente.

### Timeout implícito
As tentativas de reconexão têm limite definido (`MAX_RECON`), evitando loops infinitos.

### Sincronização com fila e semáforo
Garantem comunicação segura entre tasks e acesso organizado aos dados compartilhados.

## Registro de Eventos

Quando a rede é permitida:
![alt text](image-1.png)

Quando a rede nao é permitida. de acordo com o que foi configurado:
![alt text](image.png)

Reiniciando ate achar uma rede que possa confiar:
![alt text](image-2.png)