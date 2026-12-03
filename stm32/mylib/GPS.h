#ifndef __GPS_H
#define __GPS_H
#include "stm32f1xx_hal.h"
#include "string.h"
#include "usart.h"

#define data_long 50
#define USART_REC_LEN  			200  	//�����������ֽ��� 200
#define EN_USART1_RX 			1		//ʹ�ܣ�1��/��ֹ��0������1����
#define false 0
#define true 1  
//�������鳤��
#define GPS_Buffer_Length 80
#define UTCTime_Length 11
#define latitude_Length 11
#define N_S_Length 2
#define longitude_Length 12
#define E_W_Length 2 	


extern uint8_t uart_rx;						//uart�������ݻ�����
extern uint8_t uart_rx_data[USART_REC_LEN]; //uart�������ݻ�������






typedef struct SaveData //��Ž������ݵĽṹ��
{
	char GPS_Buffer[GPS_Buffer_Length];
	char isGetData;		//�Ƿ��ȡ��GPS����
	char isParseData;	//�Ƿ�������
	char UTCTime[UTCTime_Length];		//UTCʱ��
	char latitude[latitude_Length];		//γ��
	char N_S[N_S_Length];		//N/S
	char longitude[longitude_Length];		//����
	char E_W[E_W_Length];		//E/W
	char isUsefull;		//��λ��Ϣ�Ƿ���Ч
} _SaveData;


extern uint8_t bei_dou_data_huan_chong[50];
extern _SaveData Save_Data;

void parseGpsBuffer(void);
void xian_shi_wei_du(void);
void xian_shi_jing_du(void);

extern float g_lat;
extern float g_lon;
extern uint8_t g_gps_valid;

#endif
