# Controle de Persiana Automática - Embarcatech

Este projeto implementa um sistema embarcado para controle automático de persianas utilizando Raspberry Pi Pico, sensor LDR, servo motor, botão de controle, LED RGB e display OLED.

## Funcionalidades

- **Controle automático da persiana** baseado na intensidade de luz ambiente (LDR).
- **Controle manual de acionamento** via botão físico.
- **Indicação visual** do estado da persiana com LED RGB.
- **Exibição de informações** no display OLED (nível de luz, estado, posição, velocidade).
- **Feedback serial** para depuração.

## Componentes Utilizados

- Raspberry Pi Pico
- Servo motor
- Sensor LDR (fotoresistor)
- Display OLED I2C (SSD1306)
- LED RGB
- Botão de pressão

## Como funciona

- O sistema lê o nível de luz ambiente e abre/fecha a persiana automaticamente.
- O botão permite alternar a velocidade do movimento.
- O LED RGB indica o estado atual (abrindo, fechando, aberta, fechada).
- O display OLED mostra informações em tempo real.
- Mensagens de status são enviadas via serial para depuração.

## Pinagem

| Função        | Pino Pico |
|---------------|-----------|
| Servo         | 8         |
| LDR (ADC)     | 28        |
| LED Vermelho  | 11        |
| LED Verde     | 12        |
| LED Azul      | 13        |
| Botão         | 5         |
| I2C SDA       | 14        |
| I2C SCL       | 15        |

## Compilação e Upload (VS Code)

1. Instale a extensão **Raspberry Pi Pico** no VS Code.
2. Abra a pasta do projeto no VS Code.
3. Clique em **Compile Project** na aba extensão ou na barra inferior.
4. Conecte o Raspberry Pi Pico ao computador em modo bootloader (segure o botão BOOTSEL ao conectar).
5. Clique em **Run Project(USB)** na aba extensão ou na barra inferior.
6. Abra o terminal serial integrado para visualizar as mensagens de depuração.

## Estrutura do Código

- `Trabalho_SE_17.c`: Código principal do sistema embarcado.
- `lib/ssd1306.h`: Biblioteca para controle do display OLED.
- `lib/font.h`: Fontes para o display.

## Licença

Projeto acadêmico para fins educacionais.

---

Desenvolvido por Embarcatech.

**Equipe Técnica:** 
[Bruna Alves de Barros](https://github.com/Brunis1108)\
[Eder Renato da Silva Cardoso Casar](https://github.com/EderRenato)\
[Mariana Farias Silva](https://github.com/marifariasz)\
[Matheus Pereira Alves](https://github.com/Beroradin)

