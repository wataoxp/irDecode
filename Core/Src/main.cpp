#include <irCommon.h>
#include "irEncode.h"
#include "irDecode.h"
#include "so1602.h"
#include "mylib.h"

#include <stdio.h>
#include <string.h>

namespace RxIR{

constexpr uint32_t ReceiveTimerPsc = 64;

constexpr uint32_t rxMaxBufSize = 255;
constexpr uint32_t rxChannel = LL_DMA_CHANNEL_1;

constexpr uint32_t tiChannel = LL_TIM_CHANNEL_CH1;
constexpr uint32_t AutoReload = UINT16_MAX/2;		//UIFで受信を停止するので、短い方が効率的
}

static uint16_t RxData[RxIR::rxMaxBufSize];

uint32_t IR_ReceiveInit(DMA_TypeDef *DMAx,TIM_TypeDef *TIMx,DMA& dma,TIM& tim,irDecode& ir,GPIO_TypeDef *GPIOx,uint32_t Pin,uint32_t Alternate);

__IO bool AccessStartFlag = false;
__IO bool CompleteFlag = false;

int main(void)
{
	constexpr CoreClock ClockSource = PLLCLOCK;

	LL_APB1_GRP1_EnableClock(LL_APB1_GRP1_PERIPH_PWR);
	LL_APB2_GRP1_EnableClock(LL_APB2_GRP1_PERIPH_SYSCFG);

	RCC_Config(ClockSource, rccStatus::InternalClock);

	using Delay = DelayMode::Standard;
	Delay::Init(ClockSource);

	irDecode RxIR(RxData);
	uint32_t DecodeSize;

	I2C i2c(I2C1);
	I2C_Config(ClockSource, i2c, GPIOA, Pin9, LL_GPIO_AF_6, GPIOA, Pin10, LL_GPIO_AF_6);
	SO1602 lcd(i2c);

	char str[20] = "Test";
	lcd.Init<Delay>(ClockSource);
	lcd.SetCusor(0, 0);
	lcd.StringLCD(str, strlen(str));

	DMA dma(DMA1);
	TIM tim(TIM3);

	IR_ReceiveInit(DMA1, TIM3, dma, tim, RxIR, GPIOA, Pin6, LL_GPIO_AF_1);
	tim.EnablePulse(LL_TIM_CHANNEL_CH1);
	tim.EnableTimer();

	LL_TIM_ClearFlag_CC1(TIM3);
	LL_TIM_EnableIT_CC1(TIM3);

	__NVIC_SetPriority(TIM3_TIM4_IRQn, 0);
	__NVIC_EnableIRQ(TIM3_TIM4_IRQn);

	while(1)
	{
		while(AccessStartFlag != true);
		AccessStartFlag = false;
		LL_TIM_ClearFlag_UPDATE(TIM3);
		LL_TIM_EnableIT_UPDATE(TIM3);
		dma.StartDMA(LL_DMA_CHANNEL_1, 255);	// 途中で止める想定

		while(CompleteFlag != true);
		CompleteFlag = false;
		dma.StopDMA(LL_DMA_CHANNEL_1);

		LL_TIM_EnableIT_CC1(TIM3);
		DecodeSize = RxIR.Decode(RxIR::rxMaxBufSize);

		sprintf(str,"0x%08lX",RxIR.GetDecodeWord(0));
		lcd.PointClear(0);
		lcd.StringLCD(str, strlen(str));

		sprintf(str,"0x%08lX",RxIR.GetDecodeWord(1));
		lcd.PointClear(1);
		lcd.StringLCD(str, strlen(str));
	}
}

extern "C"{
void TIM3_TIM4_IRQHandler(void)
{
	//初回パルス検出時、DMA開始
	if(LL_TIM_IsActiveFlag_CC1(TIM3) != 0)
	{
		LL_TIM_ClearFlag_CC1(TIM3);
		LL_TIM_DisableIT_CC1(TIM3);
		AccessStartFlag = true;
	}
	//オーバーフロー時、信号受信の完了
	else if(LL_TIM_IsActiveFlag_UPDATE(TIM3) != 0)
	{
		LL_TIM_ClearFlag_UPDATE(TIM3);
		LL_TIM_DisableIT_UPDATE(TIM3);
		CompleteFlag = true;
	}
}
}

uint32_t IR_ReceiveInit(DMA_TypeDef *DMAx,TIM_TypeDef *TIMx,DMA& dma,TIM& tim,irDecode& ir,GPIO_TypeDef *GPIOx,uint32_t Pin,uint32_t Alternate)
{
	GPIO TI1(GPIOx,Pin);
	uint32_t ret = 0;

	TIM_Config(tim,RxIR::ReceiveTimerPsc,RxIR::AutoReload);
	ret += tim.ConfigInput(RxIR::tiChannel,LL_TIM_IC_POLARITY_FALLING);
	ret += tim.ConfigDMA(RxIR::tiChannel, LL_TIM_CCDMAREQUEST_CC);

	ret += TI1.Begin();
	TI1.SetParameter(LL_GPIO_PULL_NO, LL_GPIO_MODE_ALTERNATE, LL_GPIO_SPEED_FREQ_LOW, LL_GPIO_OUTPUT_PUSHPULL);
	TI1.AlternateInit(Alternate);

	LL_TIM_SetUpdateSource(TIMx, LL_TIM_UPDATESOURCE_COUNTER);
	DMA_Config(dma, RxIR::rxChannel, LL_DMAMUX_REQ_TIM3_CH1, (uint32_t*)ir.GetDecodeAddress(), tim.GetCCxRegAddr(RxIR::tiChannel));
	LL_DMA_SetDataTransferDirection(DMAx, RxIR::rxChannel, LL_DMA_DIRECTION_PERIPH_TO_MEMORY);
	LL_DMA_SetMemorySize(DMAx, RxIR::rxChannel,  LL_DMA_MDATAALIGN_HALFWORD);

	return ret;
}
