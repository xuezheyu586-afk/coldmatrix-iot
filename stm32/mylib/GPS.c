#include "GPS.h"
#include "uart3_comm.h"
#include <stdlib.h>

uint8_t bei_dou_data_huan_chong[50];

_SaveData Save_Data;

uint8_t uart_rx;
uint8_t uart_rx_data[USART_REC_LEN];

float g_lat = 0.0f;
float g_lon = 0.0f;
uint8_t g_gps_valid = 0;

static float NmeaToDecimal(const char *nmea, const char *ew)
{
    float val = atof(nmea);
    float deg;
    if (strlen(nmea) == 0) return 0.0f;
    if (ew[0] == 'N' || ew[0] == 'S')
    {
        deg = (int)(val / 100);
        val = deg + (val - deg * 100) / 60.0f;
        if (ew[0] == 'S') val = -val;
    }
    else
    {
        deg = (int)(val / 100);
        val = deg + (val - deg * 100) / 60.0f;
        if (ew[0] == 'W') val = -val;
    }
    return val;
}

uint8_t uart_rx_data_ji_shu;
uint8_t stop;


void parseGpsBuffer()
{
	char *subString;
	char *subStringNext;
	char i = 0;

	/* 超时保护：如果stop=1超过2秒，强制重启接收 */
	static uint32_t stopTick = 0;
	if (stop)
	{
		if (stopTick == 0) stopTick = HAL_GetTick();
		if (HAL_GetTick() - stopTick > 2000)
		{
			stop = 0;
			stopTick = 0;
			memset(uart_rx_data, 0, USART_REC_LEN);
			HAL_UART_Receive_IT(&huart2, &uart_rx, 1);
		}
	}
	else
	{
		stopTick = 0;
	}

	if (Save_Data.isGetData)
	{
		Save_Data.isGetData = false;

		for (i = 0 ; i <= 6 ; i++)
		{
			if (i == 0)
			{
				if ((subString = strstr(Save_Data.GPS_Buffer, ",")) == NULL)
                {
                    memset(uart_rx_data, 0, USART_REC_LEN);      //���
                    stop=0;//���½���
                    HAL_UART_Receive_IT(&huart2,&uart_rx,1);
                }
					//errorLog(1);	//��������
			}
			else
			{
				subString++;
				if ((subStringNext = strstr(subString, ",")) != NULL)
				{
					char usefullBuffer[2]; 
					switch(i)
					{
						case 1:memcpy(Save_Data.UTCTime, subString, subStringNext - subString);break;	//��ȡUTCʱ��
						case 2:memcpy(usefullBuffer, subString, subStringNext - subString);break;	//��ȡUTCʱ��
						case 3:memcpy(Save_Data.latitude, subString, subStringNext - subString);break;	//��ȡγ����Ϣ
						case 4:memcpy(Save_Data.N_S, subString, subStringNext - subString);break;	//��ȡN/S
						case 5:memcpy(Save_Data.longitude, subString, subStringNext - subString);break;	//��ȡ������Ϣ
						case 6:memcpy(Save_Data.E_W, subString, subStringNext - subString);break;	//��ȡE/W

						default:break;
					}

					subString = subStringNext;
					Save_Data.isParseData = true;
					if(usefullBuffer[0] == 'A')
                    {
                        Save_Data.isUsefull = true;
                        g_lat = NmeaToDecimal(Save_Data.latitude, Save_Data.N_S);
                        g_lon = NmeaToDecimal(Save_Data.longitude, Save_Data.E_W);
                        g_gps_valid = 1;
                        stop=0;
                        memset(uart_rx_data, 0, USART_REC_LEN);
                        HAL_UART_Receive_IT(&huart2,&uart_rx,1);
                    }
						
					else if(usefullBuffer[0] == 'V')
                    {
                        Save_Data.isUsefull = false;
                        g_gps_valid = 0;
                        stop=0;
                        memset(uart_rx_data, 0, USART_REC_LEN);
                        HAL_UART_Receive_IT(&huart2,&uart_rx,1);
                    }
				}
				else
				{
					stop=0;//���½���
                    memset(uart_rx_data, 0, USART_REC_LEN);      //���
                    HAL_UART_Receive_IT(&huart2,&uart_rx,1);
				}
			}
		}
	}
}




void HAL_UART_RxCpltCallback(UART_HandleTypeDef *huart)
{
    if(huart->Instance == USART2)
    {
        if(uart_rx == '$')
        {
            uart_rx_data_ji_shu=0;
        }
        uart_rx_data[uart_rx_data_ji_shu++]=uart_rx;
        if(uart_rx_data[0] == '$' && uart_rx_data[4] == 'M' && uart_rx_data[5] == 'C')
		{
			if(uart_rx == '\n')
            {
                memset(Save_Data.GPS_Buffer, 0, GPS_Buffer_Length);
                memcpy(Save_Data.GPS_Buffer, uart_rx_data, uart_rx_data_ji_shu);
                Save_Data.isGetData = true;
                uart_rx_data_ji_shu = 0;
                memset(uart_rx_data, 0, USART_REC_LEN);
                HAL_UART_AbortReceive_IT(&huart2);
                stop=1;
            }
		}
        if(uart_rx_data_ji_shu>=USART_REC_LEN)
        {
            uart_rx_data_ji_shu=0;
        }
        if(stop==0)
        {
            HAL_UART_Receive_IT(&huart2,&uart_rx,1);
        }
    }
    else if(huart->Instance == USART3)
    {
        UART3_RxIrqHandler();
    }
}



