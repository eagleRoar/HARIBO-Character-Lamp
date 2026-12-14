/**********************************************************************/
/**********************无锡矽杰微电子有限公司**************************/
/**********************项目: 各类定义头文件****************************/
/**********************************************************************/             
/*;        __________
;         |          | 
; IPWM1---|P70   P71 |---IPWM0  
; IPWM0---|P52   P51 |---IPWM1   
; IPWM2---|P53   P50 |---IPWM2   
; IPWM3---|P54   P56 |---IPWM4   
; IPWM4---|P57   P55 |---IPWM3  
;   GND---|GND   VCC |---VCC
;  PWM2---|P60   P67 |---PWM4  
;  PWM1---|P61   P66 |---PWM3  
;  PWM0---|P62   P65 |---IPWM0   
; IPWM2---|P63   P64 |---IPWM1  
;         |__________|*/
//************************************/
//-----------指令定义---------------- 
//************************************/
#define EI()  __asm__(" ei ")
#define DI()  __asm__(" di ")
#define NOP() __asm__(" nop ")
#define CWDT() __asm__(" CWDT ")
#define SLEEP() __asm__(" sleep ")
/************************************/
//-----------寄存器读写示例----------  
/************************************/
#define CONTW(VAL)			__asm__("mov a,@"#VAL"\n ctw")			//CTW = VAL：CONT寄存器赋值
#define IOCP_W(REG,VAL)		__asm__("mov a,@"#VAL"\n iw "#REG)		//REG = VAL：IOC页寄存器赋值
#define IOCP_W1(REG,VAL)	__asm__("mov a,"#VAL"\n iw "#REG)	    //REG = VAL：IOC页寄存器与寄存器赋值,调用时变量前加下划线
#define IOCP_R(RAM,REG)		__asm__("ir "#REG"\n mov "#RAM",a")		//RAM = REG：IOC页寄存器读值

#define IOCP_W_AND(REG,VAL) __asm__("ir "#REG"\n and a,@"#VAL"\n iw "#REG)//REG & VAL -> REG
#define IOCP_W_OR(REG,VAL)  __asm__("ir "#REG"\n or a,@"#VAL"\n iw "#REG) //REG | VAL -> REG

#define PUSH(A_REG,R3_REG)	__asm__("mov "#A_REG",a\n swap "#A_REG"\n swapa STATUS\n mov "#R3_REG",a")	//中断入栈保护	
#define POP(A_REG,R3_REG)	__asm__("swapa "#R3_REG"\n mov STATUS,a\n swapa "#A_REG)					//中断出栈保护恢复
//;==================================================
//;		端口寄存器定义
//;		说明:端口定义，根据实际程序进行修改
//;==================================================  
#define io_key1	    	PORT6_3   
#define io_key2	    	PORT5_3  
#define io_led1Out		PORT6_4  
#define io_led2Out		PORT6_5 
//;========================================================================
//;数据定义
//;========================================================================
#define	data_tcc 6			//;加到256溢出,1ms进一次中断 
/****************************************/
// ---------寄存器定义--------------------
/****************************************/ 
volatile __at(0x10) unsigned char A_BUFF;		//中断ACC保护RAM
volatile __at(0x11) unsigned char R3_BUFF;		//中断STATUS保护RAM
