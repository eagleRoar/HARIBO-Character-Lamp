//******************************************************************************
// 项目：哈瑞宝公仔拍拍灯 HARIBO-Character-Lamp（板号 JX-XR26027）
// 主控：XC8P8508（SOP16，IRC 8MHz / 4T，指令周期 2MHz）
// 需求：01-requirment/哈瑞宝公仔灯增加灯板款功能说明.docx
//       01-requirment/需求表 - 20261208.xlsx
// 原理图：02-schematic/JX-XR26027
// 灯珠：04-data/CF-FC3528RGBL1-Q（3528 全彩，共阳）+ 4000K 2835 白光
// 版本：见 ProjectConfig.h 的 version
//----------------------------------------------------------------------------//
// 一、引脚（以原理图和规格书为准，详见 HardwarePinMap.h）
//   P50 <-- MIC1 放大输出（Q3 3Y1 集电极，静音为低、有声响时为高，客户已确认）
//   P51 --> MIC1 偏置电源（给 R16 47K / R18 200K 供电，必须输出高，否则没声音）
//   P52 <-- SW1 轻触按键（另一端接地，靠内部上拉，按下为低）
//   P53 <-- VBUS 充电检测（VBUS 经 R14 51K / R15 100K 分压，插充电线为高）
//   P60 / P61 / P62 --> RGB 的 R / G / B（三颗 3528 并联，公共阳极接 VBAT，
//                       各色经 R20/R21/R22 10R 过来；= 硬件 PWM2 / PWM1 / PWM0）
//   P67 --> 白光 LED1..LED6（六颗 2835 全并联，经 R9 5.1R 到 P67 = PWM4，低电平亮）
//   P65 --> ZS 位置指示灯（经 R13 1K，低电平点亮）
//----------------------------------------------------------------------------//
// 二、状态模型（对应需求文档"白色外壳款 / 彩色外壳款"）
//   上电 / 休眠唤醒后默认是关灯档（客户 2026-12-14：插上电池默认不亮，必须按键）
//   档位 g_mode：白灯档 / 彩灯档 / 关灯档
//   白灯档有亮度子状态：100% -> 50% -> 25% -> 关
//   彩灯档有颜色子状态：红 -> 绿 -> 橙 -> 黄 -> 蓝 -> 粉 -> Off
//
//   轻触按键（短按，按需求表 R-05/06/07/15/16）：
//     白灯档（100/50/25/Off 任何一级）-> 彩灯档，颜色红（默认 100%）
//     彩灯档且灯亮                   -> 关灯档
//     彩灯档拍到 Off                 -> 白灯档 100%
//     关灯档                         -> 白灯档 100%
//   所以按键顺序是 白灯 -> 彩灯 -> 关灯 -> 白灯；
//   彩色外壳款没有彩灯档：白灯亮 <-> 关灯，白灯拍到 Off 时按键回白灯 100%。
//
//   声控（拍拍）：
//     P50 为高就算一拍；上电/唤醒后 700ms 内不检测，两次拍打间隔 300ms
//     白灯档：100 -> 50 -> 25 -> 关 -> 100 ...
//     彩灯档：红 -> 绿 -> 橙 -> 黄 -> 蓝 -> 粉 -> Off -> 红 ...
//     关灯档：不响应（客户 2026-12-14：关灯档只能用按键开灯）
//
//   长按 3 秒：进入定时 30min，白光闪 1 次 + ZS 指示灯亮；
//             再长按 3 秒退出定时，白光闪 2 次 + ZS 指示灯灭。
//             "关灯档"只指第三档 MODE_OFF，这一档没有定时（长按无反应、不闪灯）；
//             第一档拍到 Off（WHITE_OFF）和第二档拍到 Off（COLOR_OFF）是档内子状态，
//             照样能长按开/关定时，切进这些 Off 子状态时定时继续计时。
//   定时结束：灯灭，档位保留（彩灯档颜色复位成红、白灯档亮度复位成 100%），
//             再拍拍就回到这个初始状态；定时中切亮度/颜色不影响计时。
//   按键切进第三档（关灯档）会取消正在跑的定时（这一档没有定时，ZS 随之熄灭）。
//----------------------------------------------------------------------------//
// 三、低压保护（需求表 R-02/R-03/R-04：保护电压 2.9V、红灯快闪 3 秒后关机）
//   芯片没有 ADC，只能读 LVD 的 VDET（VDD 是否低于 2.9V），读不到具体电压。
//   VDET 连续 100ms 有效、并且没插充电线 -> 红灯 100ms 亮/100ms 灭闪 3 秒 -> 全灭 + SLEEP。
//   休眠期间只有 P53 插充电线能唤醒（P52 按键叫不醒，对应 R-07"耗尽后仅通过充电激活"）；
//   醒来见插着线就不再睡，回主循环当"激活但关灯"的待机
//   （客户 2026-12-14：插上 Type-C 后按按键能用，不按就一直关灯）；
//   拔了线且电压还低就继续睡。
//   VBUS 经 R14 51K / R15 100K 分压到 P53，5V 时约 3.3V。
//----------------------------------------------------------------------------//
// 四、时基与输出
//   TCC 预分频 1:8（CONTW(0x02)），1 计数 = 4us，装载 6 -> 250 计数 = 1ms
//   溢出一次，中断里 TCC += 6 续装，所以 g_tick 就是 1ms。
//   RGB  ：P60/P61/P62 硬件 PWM（PWM2/PWM1/PWM0），周期 100 计数约 10kHz
//   白光 ：P67 硬件 PWM（PWM4），同样周期 100 计数，占空比只有四档写死
//   共阳/灌电流，占空比 101 = 灭，0 = 全亮（编码说明见 ProjectConfig.h）
//----------------------------------------------------------------------------//
// 五、烧录选项（在 XJIDE 里逐项确认，否则现象完全不同；对应 .mpj 选项字）
//   振荡模式         = IRC模式（IRC 频率 = 8M，系统时钟倍频 = 禁止，IRC 电压源 = LDO）
//   Clocks 分频      = 4 Clocks      （指令周期 2MHz，与 1ms 时基对应）
//   看门狗           = 禁止
//   RTC              = 禁止
//   低压复位 LVR     = 1.8V          （低于 LVD 2.9V，不干扰低压判断）
//   复位时间         = PWRT=WDT=18ms
//   P57 端口         = GPIO（P57 上拉 = 禁止）
//   P5/P6 端口唤醒   = 非独立控制    （与官方"P53 按键唤醒"例程一致，程序里用 P5ICECR=0x08）
//   P5/P6 上下拉控制 = 使能          （必须！选"屏蔽"时程序写的 PHDCR1 不生效，
//                                      P52 按键没有内部上拉，读不到低电平）
//   拉灌电流驱动增强 = P67-P66/P62-P60 四级驱动增强(IOH=110mA,IOL=130mA)
//                      （只有四级/三级/二级才加强 P60-P62、P66、P67；
//                        一级只有 P5/P6 的 50mA/60mA，白光和 RGB 会明显偏暗。
//                        这个选项还需要程序里写 P6HDCR/P6HSCR 再次使能，file_init 已处理）
//   查表范围         = 1/4K；休眠唤醒设置 = 兼容老153系列；代码加密 = 禁止
//   VDD 供电方式     = 内部5V（调试用，不影响本程序逻辑）
//******************************************************************************

#include "XC8P8508.h"
#include "XJ_8508Define.h"
#include "HardwarePinMap.h"
#include "ProjectConfig.h"

//==================== 档位 ====================//
#define MODE_WHITE          0
#define MODE_COLOR          1
#define MODE_OFF            2

//==================== 白灯亮度子状态 ====================//
#define WHITE_100           0
#define WHITE_50            1
#define WHITE_25            2
#define WHITE_OFF           3

//==================== 彩灯颜色子状态（顺序按需求原文）====================//
#define COLOR_RED           0
#define COLOR_GREEN         1
#define COLOR_ORANGE        2
#define COLOR_YELLOW        3
#define COLOR_BLUE          4
#define COLOR_PINK          5
#define COLOR_OFF           6

//==================== 全局变量 ====================//
// 中断里改、主循环里读的必须 volatile
// A_BUFF / R3_BUFF 两个中断保护字节在 XJ_8508Define.h 里已按绝对地址分配

volatile unsigned char g_tick;          // 1ms 计数（中断加 1，主循环取一个减 1，不丢拍）

unsigned char g_mode;                   // 档位 MODE_xxx
unsigned char g_white;                  // 白灯亮度 WHITE_xxx
unsigned char g_color;                  // 彩灯颜色 COLOR_xxx
unsigned char g_off_timer;              // 1 = 定时到时关灯，等下一次按键/拍拍

unsigned char g_timer_on;               // 1 = 30 分钟定时中
unsigned char g_timer_min;              // 剩余分钟 0..TIMER_MINUTES
unsigned char g_timer_sec;              // 剩余秒 0..59
unsigned char g_timer_tick;             // 秒内的 100ms 计数 0..9
unsigned char g_t100;                   // 100ms 计数 0..99

unsigned char g_key_raw;                // 上一次原始电平（1 = 按下）
unsigned char g_key_debounce;           // 去抖计数
unsigned char g_key_down;               // 1 = 已确认按下
unsigned char g_key_hold;               // 按住时长，100ms 为单位
unsigned char g_key_locked;             // 1 = 本次按住已按长按处理

unsigned int g_snd_lock;                // 声控屏蔽剩余毫秒（上电静音 / 拍打间隔共用）
unsigned char g_snd_gap;                // 距上次 P50 为高的毫秒数，0xFF = 还没开窗口

unsigned char g_flash_left;             // 还要闪几下（0 = 不闪）
unsigned char g_flash_on;               // 1 = 当前处于"亮"的半周期
unsigned char g_flash_ms;               // 半周期内已过毫秒数
unsigned char g_bat_ms;                 // 连续低压毫秒数

//==================== 函数声明 ====================//
void file_init(void);
void file_white_duty(unsigned char level);
void file_rgb_out(unsigned char red, unsigned char green, unsigned char blue);
void file_rgb_color(unsigned char color);
void file_all_off(void);
void file_output(void);
void file_key_step(void);
void file_sound_step(void);
void file_timer_toggle(void);
void file_flash_start(unsigned char count);
void file_flash_task(void);
void file_task_1ms(void);
void file_task_100ms(void);
void file_wait_100ms(unsigned char count);
void file_shutdown(void);
void file_power_on(void);

//==============================================================================
// 白光占空比：level 0 = 100%，1 = 50%，2 = 25%，其它 = 灭
// P67 = PWM4，周期 100，共阳灌电流，所以 101 = 灭、0 = 全亮
// IOCP_W 的参数只能是数字字面量（宏名不会被展开），所以这里写死四档
//==============================================================================
void file_white_duty(unsigned char level)
{
    if (level == WHITE_100)
    {
        IOCP_W(PDCL4, 0);               /* 100% */
    }
    else if (level == WHITE_50)
    {
        IOCP_W(PDCL4, 50);              /* 50% */
    }
    else if (level == WHITE_25)
    {
        IOCP_W(PDCL4, 76);              /* 25%：101 拍里高 76 拍，只剩 25 拍低电平 */
    }
    else
    {
        IOCP_W(PDCL4, 101);             /* 灭：占空比大于周期，引脚恒高 */
    }
}

//==============================================================================
// RGB 输出：每路 0 = 灭，1 = 半亮，2 = 全亮
// 共阳灌电流，占空比 101（比周期 100 大 1）= 输出恒高 = 灭，50 = 半亮，0 = 全亮
// 通道对应：红 -> PWM2 (P60)，绿 -> PWM1 (P61)，蓝 -> PWM0 (P62)
// 若实测红绿蓝错位，把下面三段 PDCL 互换即可
//==============================================================================
void file_rgb_out(unsigned char red, unsigned char green, unsigned char blue)
{
    if (red == 0)
    {
        IOCP_W(PDCL2, 101);
    }
    else if (red == 1)
    {
        IOCP_W(PDCL2, 50);
    }
    else
    {
        IOCP_W(PDCL2, 0);
    }

    if (green == 0)
    {
        IOCP_W(PDCL1, 101);
    }
    else if (green == 1)
    {
        IOCP_W(PDCL1, 50);
    }
    else
    {
        IOCP_W(PDCL1, 0);
    }

    if (blue == 0)
    {
        IOCP_W(PDCL0, 101);
    }
    else if (blue == 1)
    {
        IOCP_W(PDCL0, 50);
    }
    else
    {
        IOCP_W(PDCL0, 0);
    }
}

//==============================================================================
// 彩灯颜色：红、绿、橙、黄、蓝、粉、Off（顺序按需求原文）
//==============================================================================
void file_rgb_color(unsigned char color)
{
    if (color == COLOR_RED)
    {
        file_rgb_out(2, 0, 0);
    }
    else if (color == COLOR_GREEN)
    {
        file_rgb_out(0, 2, 0);
    }
    else if (color == COLOR_ORANGE)         /* 橙：红全亮 + 绿半亮 */
    {
        file_rgb_out(2, 1, 0);
    }
    else if (color == COLOR_YELLOW)
    {
        file_rgb_out(2, 2, 0);
    }
    else if (color == COLOR_BLUE)
    {
        file_rgb_out(0, 0, 2);
    }
    else if (color == COLOR_PINK)
    {
        file_rgb_out(2, 0, 2);
    }
    else
    {
        file_rgb_out(0, 0, 0);
    }
}

//==============================================================================
// 全灭（含 ZS 指示灯）
//==============================================================================
void file_all_off(void)
{
    file_white_duty(WHITE_OFF);
    file_rgb_out(0, 0, 0);
    PIN_ZS_LED = ZS_OFF;
}

//==============================================================================
// 把当前状态输出到灯上（定时提醒闪灯优先，其次按档位）
//==============================================================================
void file_output(void)
{
    if (g_flash_left != 0)
    {
        /* 闪灯期间用白光盖住当前档位 */
        if (g_flash_on)
        {
            file_white_duty(WHITE_100);
        }
        else
        {
            file_white_duty(WHITE_OFF);
        }
        file_rgb_out(0, 0, 0);
    }
    else if (g_off_timer == 0 && g_mode == MODE_WHITE && g_white != WHITE_OFF)
    {
        file_white_duty(g_white);
        file_rgb_out(0, 0, 0);
    }
    else if (g_off_timer == 0 && g_mode == MODE_COLOR && g_color != COLOR_OFF)
    {
        file_white_duty(WHITE_OFF);
        file_rgb_color(g_color);
    }
    else
    {
        file_white_duty(WHITE_OFF);
        file_rgb_out(0, 0, 0);
    }

    if (g_timer_on)
    {
        PIN_ZS_LED = ZS_ON;
    }
    else
    {
        PIN_ZS_LED = ZS_OFF;
    }
}

//==============================================================================
// 短按：白灯档(任意一级) -> 彩灯档 -> 关灯 -> 白灯档
// 白色外壳款（需求表 R-05/06/07/15/16）：
//   白灯档任何一级（含拍到 Off）按按键都进彩灯档，默认红色 100%
//   彩灯亮着时按按键 -> 关灯；彩灯拍到 Off 时按按键 -> 回第一档白光
// 彩色外壳款（需求表 R-10/11/17）：白光亮着 -> 关灯；白光 Off / 关灯 -> 白灯 100%
// 定时到点关灯后按按键：直接点亮本档初始状态（红 或 白光 100%）
//==============================================================================
void file_key_step(void)
{
#if LAMP_VARIANT == LAMP_VARIANT_WHITE
    if (g_off_timer)
    {
        g_off_timer = 0;                /* 定时到点关灯，按键重新点亮本档 */
    }
    else if (g_mode == MODE_WHITE)
    {
        g_mode = MODE_COLOR;
        g_color = COLOR_RED;
    }
    else if (g_mode == MODE_COLOR && g_color != COLOR_OFF)
    {
        g_mode = MODE_OFF;
        g_timer_on = 0;                 /* 第三档（关灯档）没有定时，切进来就取消 */
    }
    else
    {
        g_mode = MODE_WHITE;
        g_white = WHITE_100;
    }
#else
    if (g_off_timer)
    {
        g_off_timer = 0;
    }
    else if (g_mode == MODE_WHITE && g_white != WHITE_OFF)
    {
        g_mode = MODE_OFF;
        g_timer_on = 0;                 /* 第三档（关灯档）没有定时，切进来就取消 */
    }
    else
    {
        g_mode = MODE_WHITE;
        g_white = WHITE_100;
    }
#endif

    file_output();
}

//==============================================================================
// 拍拍：白灯切亮度、彩灯切颜色、关灯点亮
//==============================================================================
void file_sound_step(void)
{
    if (g_off_timer)
    {
        /* 定时刚关灯，第一次拍拍回到本档初始状态 */
        g_off_timer = 0;
        if (g_mode == MODE_COLOR)
        {
            g_color = COLOR_RED;
        }
        else
        {
            g_mode = MODE_WHITE;
            g_white = WHITE_100;
        }
    }
    else if (g_mode == MODE_COLOR)
    {
        g_color++;
        if (g_color > COLOR_OFF)
        {
            g_color = COLOR_RED;
        }
    }
    else if (g_mode == MODE_WHITE)
    {
        g_white++;
        if (g_white > WHITE_OFF)
        {
            g_white = WHITE_100;
        }
    }
    else
    {
        g_mode = MODE_WHITE;            /* 关灯档已被调用处拦掉，这里只是兜底 */
        g_white = WHITE_100;
    }

    file_output();
}

//==============================================================================
// 长按：进入/退出 30 分钟定时
//==============================================================================
void file_timer_toggle(void)
{
    if (g_timer_on)
    {
        g_timer_on = 0;
        file_flash_start(2);            /* 退出：白光闪 2 次 */
    }
    else
    {
        g_timer_on = 1;
        g_timer_min = TIMER_MINUTES;
        g_timer_sec = 59;               /* 从 59 开始，第一分钟是完整 60 秒 */
        g_timer_tick = 0;
        file_flash_start(1);            /* 进入：白光闪 1 次 */
    }

    file_output();
}

//==============================================================================
// 定时提醒闪灯：亮 FLASH_ON_MS、灭 FLASH_OFF_MS，闪 count 次
//==============================================================================
void file_flash_start(unsigned char count)
{
    g_flash_left = count;
    g_flash_on = 1;
    g_flash_ms = 0;
}

void file_flash_task(void)
{
    if (g_flash_left == 0)
    {
        return;
    }

    g_flash_ms++;
    if (g_flash_on)
    {
        if (g_flash_ms < FLASH_ON_MS)
        {
            return;
        }
    }
    else
    {
        if (g_flash_ms < FLASH_OFF_MS)
        {
            return;
        }
    }

    g_flash_ms = 0;

    if (g_flash_on)
    {
        g_flash_on = 0;                 /* 亮结束，转灭 */
    }
    else
    {
        g_flash_left--;                 /* 灭结束，一次完整的闪烁做完 */
        g_flash_on = 1;
        if (g_flash_left == 0)
        {
            g_flash_on = 0;             /* 全部闪完，回到档位输出 */
        }
    }

    file_output();
}

//==============================================================================
// 1ms 任务：按键、声控、低压、定时闪灯
//==============================================================================
void file_task_1ms(void)
{
    unsigned char key_sense;
    unsigned char sound;

    /*---------------- 按键 ----------------*/
#if KEY_DOWN == 0
    key_sense = (PORT5 & PIN_BUTTON_MASK) ? 0 : 1;   /* 按下为低，1 = 按下 */
#else
    key_sense = (PORT5 & PIN_BUTTON_MASK) ? 1 : 0;
#endif

    if (key_sense != g_key_raw)
    {
        g_key_raw = key_sense;
        g_key_debounce = 0;
    }
    else if (g_key_debounce < KEY_DEBOUNCE_MS)
    {
        g_key_debounce++;
    }

    if (g_key_debounce >= KEY_DEBOUNCE_MS && g_key_down != g_key_raw)
    {
        g_key_down = g_key_raw;
        if (g_key_down)
        {
            g_key_hold = 0;
            g_key_locked = 0;
        }
        else if (g_key_locked == 0)
        {
            file_key_step();            /* 松手且没被长按吃掉 = 短按 */
        }
    }

    /*---------------- 声控 ----------------*/
    /* P50 为高算一次；为滤掉 1ms 单点毛刺，要在 SOUND_FILTER_MS 内第二次见到高才触发
       （不要求连续为高，MIC 输出可能是音频脉冲串，连续判会漏拍）。
       g_snd_lock 里剩下的毫秒内再多次为高也算同一次；上电/唤醒时它先被设成
       SOUND_START_MUTE_MS，开头这段就是静音期。关灯档只认按键（客户要求），不检测 */
    if (g_snd_lock != 0)
    {
        g_snd_lock--;
        g_snd_gap = 0xFF;
    }
    else if (g_mode == MODE_OFF)
    {
        g_snd_gap = 0xFF;
    }
    else
    {
        /* 有声 = P50 到有效电平，极性只由 MIC_ACTIVE_LOW 决定（见 HardwarePinMap.h） */
#if MIC_ACTIVE_LOW
        sound = ((PORT5 & PIN_MIC_MASK) ? 0 : 1);
#else
        sound = ((PORT5 & PIN_MIC_MASK) ? 1 : 0);
#endif

        if (sound)
        {
            if (g_snd_gap < SOUND_FILTER_MS)
            {
                g_snd_gap = 0xFF;           /* 窗口内第二次见到高 = 有效拍打 */
                g_snd_lock = SOUND_LOCKOUT_MS;
                file_sound_step();
            }
            else
            {
                g_snd_gap = 0;              /* 第一次见到高，开窗口等第二次 */
            }
        }
        else if (g_snd_gap != 0xFF)
        {
            g_snd_gap++;                    /* 窗口计时，走到 0xFF 就失效 */
        }
    }

    /*---------------- 低压 ----------------*/
    /* 插着充电线时不做低电关机：客户要求插上 Type-C 就是激活待机、能按键使用，
       充电时电池电压本来就会被拉低，不能在这里触发红闪 */
    if (VDET && PIN_VBUS != VBUS_PLUGGED)
    {
        if (g_bat_ms < BATTERY_FILTER_MS)
        {
            g_bat_ms++;
        }
    }
    else
    {
        g_bat_ms = 0;
    }

    /*---------------- 定时提醒闪灯 ----------------*/
    file_flash_task();

    /*---------------- 100ms 任务 ----------------*/
    g_t100++;
    if (g_t100 >= 100)
    {
        g_t100 = 0;
        file_task_100ms();
    }
}

//==============================================================================
// 100ms 任务：长按计时、30 分钟倒计时
//==============================================================================
void file_task_100ms(void)
{
    if (g_key_down && g_key_hold < 100)
    {
        g_key_hold++;
        if (g_key_locked == 0 && g_key_hold >= (KEY_LONG_PRESS_MS / 100))
        {
            g_key_locked = 1;           /* 这次长按被吃掉，松手不再当短按 */
            if (g_mode != MODE_OFF)     /* 第三档（关灯档）没有定时；第一/二档的 Off 子状态照常可以定时 */
            {
                file_timer_toggle();
            }
        }
    }

    if (g_timer_on)
    {
        g_timer_tick++;                 /* 10 个 100ms = 1 秒 */
        if (g_timer_tick >= 10)
        {
            g_timer_tick = 0;

            if (g_timer_sec != 0)
            {
                g_timer_sec--;
            }
            else
            {
                g_timer_sec = 59;
                if (g_timer_min != 0)
                {
                    g_timer_min--;
                }

                if (g_timer_min == 0)   /* 30 分钟到点：关灯，档位保留 */
                {
                    g_timer_on = 0;
                    g_off_timer = 1;
                    if (g_mode == MODE_COLOR)
                    {
                        g_color = COLOR_RED;
                    }
                    else
                    {
                        g_mode = MODE_WHITE;
                        g_white = WHITE_100;
                    }
                    file_output();
                }
            }
        }
    }
}

//==============================================================================
// 阻塞等待 count x 100ms（关机流程里用，不跑任务）
//==============================================================================
void file_wait_100ms(unsigned char count)
{
    unsigned char ms;

    while (count != 0)
    {
        count--;
        ms = 100;
        while (ms != 0)
        {
            if (g_tick)
            {
                g_tick--;
                ms--;
            }
        }
    }
}

//==============================================================================
// 低压关机：红灯闪 3 秒 -> 全灭休眠
// 休眠唤醒源只有 P53 插充电线（客户 2026-12-14：低电后靠充电恢复，按键叫不醒，
// 对应需求 R-07"耗尽后仅通过充电才能重新开机"；这样也不存在按键唤醒吞按键的问题）
// 插线唤醒后：插着线就不再睡，回主循环当"激活但关灯"，按键可用、不按一直关灯；
// 拔掉线且电压仍低就回到循环顶部接着睡
// 彩色外壳款没有 RGB，用白光闪（需求表两款都写"红灯闪烁"）
//==============================================================================
void file_shutdown(void)
{
    unsigned char i;

    file_all_off();

    for (i = 0; i < LOWBAT_FLASH_COUNT; i++)
    {
#if LAMP_VARIANT == LAMP_VARIANT_WHITE
        file_rgb_out(1, 0, 0);          /* 红灯半亮：全亮约 170mA 超 IOL 130mA，半亮减半 */
#else
        file_white_duty(WHITE_50);      /* 白光半亮：全亮约 137mA 超 IOL 130mA，半亮减半 */
#endif
        file_wait_100ms(LOWBAT_FLASH_WAIT);

#if LAMP_VARIANT == LAMP_VARIANT_WHITE
        file_rgb_out(0, 0, 0);
#else
        file_white_duty(WHITE_OFF);
#endif
        file_wait_100ms(LOWBAT_FLASH_WAIT);
    }

    while (1)
    {
        file_all_off();
        PIN_MIC_POWER = 0;              /* 麦克风偏置也关掉，休眠电流最小 */

        /* 插着充电线时 P53 一直是高，没有电平变化就不会有唤醒源，所以不睡；
           直接回主循环当"激活但关灯"，按键照样能用 */
        if (PIN_VBUS == VBUS_PLUGGED)
        {
            return;
        }

        /* 唤醒源只有 P53 插充电线（bit3），P52 按键不唤醒 */
        P5ICECR = 0x08;
        ISR = 0;
        DI();
        IOCP_W(IMR, 0x08);
        SLEEP();
        NOP();
        NOP();
        NOP();
        NOP();
        CWDT();

        /* 唤醒后恢复 1ms 时基 */
        CONTW(0x02);
        IOCP_W(WDTCR, 0x00);
        TCC = 6;
        ISR = 0;
        IOCP_W(IMR, 0x01);
        EI();

        /* 插线唤醒：插着线就是"激活关灯"待机；电压也回来了就是正常恢复。
           两者都不是就回到循环顶部接着睡，不亮灯也不闪。
           这里不再等 500ms：只有插线能唤醒，插着线就直接放行，等了反而让
           插线后的前 0.5 秒按键没反应 */
        if (PIN_VBUS == VBUS_PLUGGED || VDET == 0)
        {
            return;
        }
    }
}

//==============================================================================
// 上电状态：关灯（客户要求插上电池默认不亮，必须按键触发），定时关
// 白灯/彩灯的子状态先放本档初始值，按键点亮时直接用
//==============================================================================
void file_power_on(void)
{
    g_mode = MODE_OFF;
    g_white = WHITE_100;
    g_color = COLOR_RED;
    g_off_timer = 0;

    g_timer_on = 0;
    g_timer_min = 0;
    g_timer_sec = 0;
    g_timer_tick = 0;

    g_flash_left = 0;
    g_flash_on = 0;
    g_flash_ms = 0;

    /* 上电/唤醒后先挡 700ms 再听，避免拨动开关的动静被当成一次拍打 */
    g_snd_lock = SOUND_START_MUTE_MS;

    PIN_MIC_POWER = 1;                  /* 关机唤醒回来时补上麦克风偏置 */

    /* 唤醒/上电时正按着的这一次不算短按 */
#if KEY_DOWN == 0
    g_key_raw = (PORT5 & PIN_BUTTON_MASK) ? 0 : 1;
#else
    g_key_raw = (PORT5 & PIN_BUTTON_MASK) ? 1 : 0;
#endif
    g_key_down = g_key_raw;
    g_key_hold = 0;
    g_key_locked = 1;

    file_output();
}

//==============================================================================
// 中断：1ms 时基（灯光全靠硬件 PWM，这里只负责给主循环打拍子）
//==============================================================================
void int_isr(void) __interrupt
{
    __asm__("org 0x08");
    PUSH(_A_BUFF, _R3_BUFF);

    if (TCIF)
    {
        ISR = 0xFE;                     /* 先清 TCIF，再续装 TCC（与厂商例程一致） */
        TCC += 6;
        g_tick++;                       /* 用计数而不是置标志，主循环慢一拍也不丢时间 */
    }

    POP(_A_BUFF, _R3_BUFF);
}

//==============================================================================
// 初始化：时基、端口、上下拉、RGB 硬件 PWM、LVD、中断
//==============================================================================
void file_init(void)
{
    /*---------------- 时基：TCC 1:8 分频，1ms 一拍 ----------------*/
    IOCP_W(WDTCR, 0x00);                /* 看门狗禁止 */
    CONTW(0x02);                        /* TCC 预分频 1:8，1 计数 = 4us */
    TCC = 6;                            /* (256-6) x 4us = 1000us */
    ISR = 0x00;

    /*---------------- 端口 ----------------*/
    PORT5 = 0;                          /* 麦克风偏置先关，下面单独打开 */
    PORT6 = 0xA7;                       /* P60/P61/P62 高 = RGB 灭；P65/P67 高 = ZS 与白光灭 */
    PORT7 = 0;

    IOCP_W(P5CR, 0x0D);                 /* 1 = 输入：P50、P52、P53 */
    IOCP_W(P6CR, 0x00);                 /* P6 全部输出 */
    IOCP_W(P7CR, 0x00);

    /*---------------- 上下拉：只给 P52 按键开上拉 ----------------*/
    IOCP_W(PHDCR0, 0xFF);
    IOCP_W(PHDCR1, 0xFB);               /* bit2 = P52 上拉；P50 有 R18 200K 外部上拉，内部不用 */
    IOCP_W(PHDCR2, 0xFF);
    IOCP_W(PDCR, 0xFF);                 /* 下拉全关 */
    IOCP_W(P6ODCR, 0x00);
    IOCP_W(P6PHCR, 0xFF);               /* P6 上拉全关 */

    /*---------------- 灌/拉电流增强：烧录选项要选"P67-P66/P62-P60 四级(IOH=110mA,IOL=130mA)"，
      但选项只是配置字，程序里还要再使能一次（选项名就写着"需程序中使能"）。
      位极性按"1 = 使能"写；若上板发现亮度反而变暗（说明 0 才是使能），
      把下面两句的 0xFF 改成 0x00 再对比一次即可 -------------*/
    P6HDCR = 0xFF;                      /* P60..P67 强拉（高电平驱动） */
    P6HSCR = 0xFF;                      /* P60..P67 强灌（低电平驱动） */
    P5HDCR = 0xFF;
    P5HSCR = 0xFF;

    /*---------------- 麦克风偏置电源：P51 必须给高，否则麦克风没声音 ----------------*/
    PIN_MIC_POWER = 1;

    /*---------------- RGB 硬件 PWM：PWM2 -> P60(红)，PWM1 -> P61(绿)，PWM0 -> P62(蓝)
      共阳灌电流，先把占空比写成 101（输出恒高 = 灭）再使能，避免上电闪一下 -------------*/
    IOCP_W(PRDCH0, 0x00);
    IOCP_W(PRDL0, 100);
    IOCP_W(PDCL0, 101);

    IOCP_W(PRDCH1, 0x00);
    IOCP_W(PRDL1, 100);
    IOCP_W(PDCL1, 101);

    IOCP_W(PRDCH2, 0x00);
    IOCP_W(PRDL2, 100);
    IOCP_W(PDCL2, 101);

    PWM0CON = 0xA8;
    PWM1CON = 0xA8;
    PWM2CON = 0xA8;

    /*---------------- 白光硬件 PWM：PWM4 -> P67，周期也写 100，先给 101 = 灭 ----------------
      PWM4 的周期/占空比高位跟着 PRDCH3 走（demo 就是写 PRDCH3），这里周期只用低 8 位，
      高位必须清零，否则周期会被拉长、占空比档位全错 -------------*/
    IOCP_W(PRDCH3, 0x00);
    IOCP_W(PRDL4, 100);
    IOCP_W(PDCL4, 101);
    PWM4CON = 0xA8;                     /* bit6 = 0：单端输出，不做互补 */

    /*---------------- 低压检测：LVD 选 VDD，2.9V，只读 VDET 不进中断 ----------------*/
    LVDCON = LVDCON_INIT;

    /*---------------- 中断：只开 TCC ----------------*/
    IOCP_W(IMR, 0x01);
}

//==============================================================================
// 主程序
//==============================================================================
void main(void)
{
    /* 全局变量逐个赋初值（不依赖上电 RAM 内容） */
    g_tick = 0;

    g_key_raw = 0;
    g_key_debounce = 0;
    g_key_down = 0;
    g_key_hold = 0;
    g_key_locked = 0;

    g_snd_lock = 0;
    g_snd_gap = 0xFF;

    g_bat_ms = 0;
    g_t100 = 0;

    file_init();
    file_power_on();
    EI();

    while (1)
    {
        /* 中断每 1ms 给 g_tick 加 1，这里取几个就补跑几次，主循环偶尔被打断也不丢时间 */
        while (g_tick)
        {
            g_tick--;
            file_task_1ms();
        }

        /* 低压判据由 1ms 任务维护，连续 100ms 成立才走关机流程 */
        if (g_bat_ms >= BATTERY_FILTER_MS)
        {
            file_shutdown();            /* 内部睡到电压回升 */
            g_bat_ms = 0;
            file_power_on();
        }
    }
}
