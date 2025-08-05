#include <Arduino.h>
#include <EEPROM.h>
#include <math.h> // Incluído para a função pow()

// --- Configurações dos Pinos ---
#define PH_PIN A0      // Pino analógico para o sensor de pH
#define TDS_PIN A1     // Pino analógico para o sensor TDS/EC

// --- Constantes e Variáveis Globais ---

// Variáveis para o sensor de pH
float phVoltage, phValue;
float phOffset = 0.0;
const int SAMPLES_PH = 10;
#define EEPROM_PH_OFFSET_ADDR 0x20 // Endereço para o offset do pH

// Variáveis para o sensor de Condutividade (TDS Meter)
float tdsVoltage, ecValue;
// Endereços na EEPROM para salvar os fatores de calibração
#define EEPROM_KVALUE_LOW_ADDR 0x00
#define EEPROM_KVALUE_HIGH_ADDR 0x08
float kValueLow = 1.0;
float kValueHigh = 1.0;

// Constantes para conversão e leitura do TDS
const int SAMPLES_TDS = 30;
const float VREF = 5.0; // Tensão de referência do ADC (pode ser ajustado para 4.98, etc., se medido)

// Declaração antecipada das funções para que possam ser chamadas em qualquer ordem
void handleSerialCommand(String cmd);
void calibrateEc(float standardValue);
void calibratePh();
void resetEcCalibration();
void resetPhCalibration();

void setup() {
  Serial.begin(9600);
  Serial.println("Inicializando sistema de monitoramento de água (versão definitiva sem bibliotecas)...");

  // --- Carrega calibrações salvas da EEPROM ---
  // Calibração do pH
  EEPROM.get(EEPROM_PH_OFFSET_ADDR, phOffset);
  if (isnan(phOffset)) phOffset = 0.0;

  // Calibração da Condutividade
  EEPROM.get(EEPROM_KVALUE_LOW_ADDR, kValueLow);
  EEPROM.get(EEPROM_KVALUE_HIGH_ADDR, kValueHigh);
  if (isnan(kValueLow) || kValueLow <= 0.1 || kValueLow > 10.0) kValueLow = 1.0;
  if (isnan(kValueHigh) || kValueHigh <= 0.1 || kValueHigh > 10.0) kValueHigh = 1.0;

  Serial.println("Sistema pronto. Digite 'help' para ver os comandos de calibração.");
  Serial.println("-----------------------------------------------------------------");
}

void loop() {
  // --- Leitura do pH ---
  int analogBufferPH[SAMPLES_PH];
  for (int i = 0; i < SAMPLES_PH; i++) {
    analogBufferPH[i] = analogRead(PH_PIN);
    delay(10);
  }
  for (int i = 0; i < SAMPLES_PH - 1; i++) {
    for (int j = i + 1; j < SAMPLES_PH; j++) {
      if (analogBufferPH[i] > analogBufferPH[j]) {
        int temp = analogBufferPH[i];
        analogBufferPH[i] = analogBufferPH[j];
        analogBufferPH[j] = temp;
      }
    }
  }
  long avgValuePH = 0;
  for (int i = 2; i < SAMPLES_PH - 2; i++) avgValuePH += analogBufferPH[i];
  phVoltage = (float)avgValuePH * VREF / 1024.0 / (SAMPLES_PH - 4);
  // Fórmula de calibração de ponto único: ajusta a tensão lida com o offset salvo
  // para que a tensão em pH 7 seja efetivamente 2.5V na fórmula.
  phValue = 7.0 - ((phVoltage - phOffset) - 2.5) / 0.18;

  // --- Leitura da Condutividade (Lógica Manual) ---
  long avgValueTDS = 0;
  for (int i = 0; i < SAMPLES_TDS; i++) {
      avgValueTDS += analogRead(TDS_PIN);
      delay(2);
  }
  tdsVoltage = (float)avgValueTDS / SAMPLES_TDS * VREF / 1024.0;

  // Fórmula de conversão de tensão para TDS (ppm) - esta é uma aproximação comum
  float compensationCoefficient = 1.0; // Assumindo temperatura de 25°C
  float tdsValue = (133.42 * tdsVoltage * tdsVoltage * tdsVoltage - 255.86 * tdsVoltage * tdsVoltage + 857.39 * tdsVoltage) * compensationCoefficient;
  
  // Converte TDS (ppm) para EC (uS/cm). O fator pode variar de 0.5 a 0.7. Usamos 0.5 (TDS = EC * 0.5), logo EC = TDS / 0.5 = TDS * 2
  float ecValue_uS = tdsValue * 2.0; 
  
  // Converte para mS/cm
  float currentEc_raw = ecValue_uS / 1000.0;

  // Aplica o fator de calibração apropriado (K)
  if (currentEc_raw < 2.5) { // Usa o fator de baixa condutividade até 2.5 mS/cm
      ecValue = currentEc_raw * kValueLow;
  } else {
      ecValue = currentEc_raw * kValueHigh;
  }

  // --- Exibição dos Dados ---
  Serial.print("Tensao pH: ");
  Serial.print(phVoltage, 2);
  Serial.print("V  |  pH: ");
  Serial.println(phValue, 2);

  Serial.print("Tensao EC: ");
  Serial.print(tdsVoltage, 2);
  Serial.print("V  |  Condutividade: ");
  Serial.print(ecValue, 3);
  Serial.println(" mS/cm");
  Serial.println("-----------------------------------------------------------------");

  if (Serial.available() > 0) {
    String command = Serial.readStringUntil('\n');
    command.trim();
    handleSerialCommand(command);
  }

  delay(2000);
}

// --- Implementação das Funções de Calibração e Comandos ---

void handleSerialCommand(String cmd) {
  if (cmd == "help") {
    Serial.println("\n--- Comandos de Calibração ---");
    Serial.println("'ph_cal_7'    - Calibra o pH com solução tampão 7.0");
    Serial.println("'ec_cal_low'  - Calibra a condutividade com solução de 1.413 mS/cm");
    Serial.println("'ec_cal_high' - Calibra a condutividade com solução de 12.88 mS/cm");
    Serial.println("'ec_reset'    - Reseta a calibração da condutividade");
    Serial.println("'ph_reset'    - Reseta a calibração do pH");
    Serial.println("------------------------------\n");
  } 
  else if (cmd == "ph_cal_7") {
    calibratePh();
  }
  else if (cmd == "ec_cal_low") {
    calibrateEc(1.413);
  }
  else if (cmd == "ec_cal_high") {
    calibrateEc(12.88);
  }
  else if (cmd == "ec_reset") {
    resetEcCalibration();
  }
  else if (cmd == "ph_reset") {
    resetPhCalibration();
  }
  else {
    Serial.println("Comando desconhecido. Digite 'help' para a lista de comandos.");
  }
}

void calibratePh() {
  Serial.println(">>> Calibração de pH - Ponto Neutro (7.0)");
  Serial.println("1. Lave o eletrodo com água destilada e seque-o suavemente.");
  Serial.println("2. Mergulhe o eletrodo na solução tampão de pH 7.0.");
  Serial.println("3. Aguarde a leitura de tensão estabilizar e digite 'ok'.");

  while (true) {
    if (Serial.available() > 0) {
      String cmd = Serial.readStringUntil('\n');
      cmd.trim();
      if (cmd == "ok") {
        long avgValue = 0;
        for(int i=0; i<10; i++) {
          avgValue += analogRead(PH_PIN);
          delay(10);
        }
        float currentVoltage = (float)avgValue/10.0 * VREF / 1024.0;
        // O offset é a diferença da tensão lida para a tensão ideal de pH 7 (2.5V)
        phOffset = currentVoltage - 2.5; 
        
        EEPROM.put(EEPROM_PH_OFFSET_ADDR, phOffset);
        
        Serial.println("Calibração de pH concluída!");
        Serial.print("Nova tensão de referência para pH 7: ");
        Serial.print(currentVoltage, 3);
        Serial.println("V");
        Serial.print("Offset salvo: ");
        Serial.println(phOffset, 3);
        break;
      }
    }
  }
}

void calibrateEc(float standardValue) {
  Serial.print(">>> Calibração de Condutividade com solução padrão de ");
  Serial.print(standardValue, 3);
  Serial.println(" mS/cm");
  Serial.println("1. Lave o eletrodo com água destilada e seque-o.");
  Serial.println("2. Mergulhe o eletrodo na solução de calibração.");
  Serial.println("3. Aguarde a leitura estabilizar e digite 'ok'.");

  while (true) {
    if (Serial.available() > 0) {
      String cmd = Serial.readStringUntil('\n');
      cmd.trim();
      if (cmd == "ok") {
        // Faz uma leitura longa e estável para a calibração
        long avgValueTDS = 0;
        for(int i=0; i<100; i++) {
          avgValueTDS += analogRead(TDS_PIN);
          delay(5);
        }
        tdsVoltage = (float)avgValueTDS / 100.0 * VREF / 1024.0;
        
        float compensationCoefficient = 1.0; // 25°C
        float tdsValue = (133.42 * pow(tdsVoltage, 3) - 255.86 * pow(tdsVoltage, 2) + 857.39 * tdsVoltage) * compensationCoefficient;
        float rawEC_mS = (tdsValue * 2.0) / 1000.0; // Valor cru em mS/cm

        // Calcula o fator de calibração K (K = Valor Esperado / Valor Medido)
        float kValue = standardValue / rawEC_mS;

        if (standardValue == 1.413) {
            kValueLow = kValue;
            EEPROM.put(EEPROM_KVALUE_LOW_ADDR, kValueLow);
            Serial.println("Calibração de baixa condutividade concluída!");
            Serial.print("Novo fator K (Low) salvo: ");
            Serial.println(kValueLow, 3);
        } else if (standardValue == 12.88) {
            kValueHigh = kValue;
            EEPROM.put(EEPROM_KVALUE_HIGH_ADDR, kValueHigh);
            Serial.println("Calibração de alta condutividade concluída!");
            Serial.print("Novo fator K (High) salvo: ");
            Serial.println(kValueHigh, 3);
        }
        break;
      }
    }
  }
}

void resetEcCalibration() {
    kValueLow = 1.0;
    kValueHigh = 1.0;
    EEPROM.put(EEPROM_KVALUE_LOW_ADDR, kValueLow);
    EEPROM.put(EEPROM_KVALUE_HIGH_ADDR, kValueHigh);
    Serial.println("Calibração da condutividade resetada para os valores padrão (K=1.0).");
}

void resetPhCalibration() {
    phOffset = 0.0;
    EEPROM.put(EEPROM_PH_OFFSET_ADDR, phOffset);
    Serial.println("Calibração do pH resetada para o valor padrão (Offset=0.0).");
}