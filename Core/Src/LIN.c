#include "LIN.h"
#include "main.h"

uint8_t pid_Calc (uint8_t ID){
  if (ID > 0x3F) Error_Handler();

  uint8_t IDBuf[6];
  for (int i=0; i<6; i++){
    IDBuf[i] = (ID>>i)&0x01;
  }

  uint8_t P0 = (IDBuf[0]^IDBuf[1]^IDBuf[2]^IDBuf[4])&0x01;
  uint8_t P1 = ~((IDBuf[1]^IDBuf[3]^IDBuf[4]^IDBuf[5])&0x01);
  ID = ID | (P0<<6) | (P1<<7);

  return ID;
}

uint8_t checksum_Calc (uint8_t PID, uint8_t *data, int size){
  uint8_t buffer[size+2];
  uint16_t sum = 0;
  buffer[0] = PID;
  for (int i=0; i<size; i++)
  {
    buffer[i+1] = data[i];
  }

  for (int i=0; i<size+1; i++)
  {
    sum += buffer[i];
    if (sum>0xff) sum = sum-0xFF;
  }

  sum = 0xFF-sum;
  return sum;
}