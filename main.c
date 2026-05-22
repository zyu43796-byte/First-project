/************************************************
 * 水质监控系统（DS18B20纯整数版 + pH传感器 + 巴法云）
 * MCU：STC89C52 / 51单片机
 * 功能特性：防卡死串口发送、无阻塞状态机、高频干扰隔离
 ************************************************/

#include "all.h"

#define WIFI_NAME   "And"     
#define WIFI_PWD    "jszss0301"     
#define BEMFA_UID   "da04734ebfd940fb8126343665072bf0" 
#define BEMFA_TOPIC "VmnIio8w4004"     

//================ 传感器宏定义 =================
#define PH_ADC_CMD        0xE4
#define PH_SAMPLE_COUNT   8
#define PH_VREF_MV        5000UL
#define PH_CAL_MV         1550L
#define PH_CAL_X10        69L
#define PH_SLOPE_MV_X10   589L

//================ 系统与状态变量 =================
u8 run_state = 0;      // 界面状态
u8 wifi_state = 0;     // WiFi连接状态
u16 wifi_timer = 0;    // WiFi计时器

u16 adc_value = 0;
u16 temp = 0;          // 【已修正】温度值，纯整数 (如 28 表示 28℃)
u16 t_set = 30;        // 温度阈值设置

u16 ph = 69;           // pH值，放大10倍 (如 69 表示 6.9)
u16 ph_set = 70;       // pH阈值设置 (如 70 表示 7.0)

//================ 函数声明 =================
void init(void);
void lcd1602_init(void);
void DelayMs(unsigned int z);
void state_mainloop(void);
void key_mainloop(void);
void temp_mainloop(void);
void ph_mainloop(void);
void wifi_mainloop(void);

u16 ph_read_adc_average(void);
u16 ph_adc_to_value(u16 adc);
void lcd_show_ph_value(u8 line, u8 column, u16 value);
void lcd_show_voltage(u8 line, u8 column, u16 adc);

void Uart1_Init(void);
void UART_SendString(char *str);
void UART_SendInt(u16 num);
void UART_SendTemp_Fixed(u16 t);
void UART_SendPH_Fixed(u16 p);

//================================================
// 主函数
//================================================
void main()
{
    init();
    EA = 1; // 开启总中断

    while(1)
    {
        key_mainloop();
        state_mainloop();
        temp_mainloop();
        ph_mainloop();
        wifi_mainloop(); // 加入WiFi状态机任务
    }
}

//================================================
// 初始化
//================================================
void init(void)
{
    Timer2_Init();
    Uart1_Init(); // 开启串口，用于连接ESP8266
    ds18b20_init();
    lcd1602_init();
    
    P2 = 0xFF;
}

void lcd1602_init(void)
{
    LCD_Init();
    LCD_ShowString(1,1,"SYSTEM BOOTING");
    DelayMs(1000);
    LCD_Init();
}

//================================================
// 延时函数
//================================================
void DelayMs(unsigned int z)
{
    unsigned int i,j;
    for(i=z; i>0; i--)
    {
        for(j=110; j>0; j--);
    }
}

//================================================
// pH读取与处理任务
//================================================
void ph_mainloop(void)
{
    if(!f_100ms_mq) return;
    f_100ms_mq = 0;

    adc_value = ph_read_adc_average();
    ph = ph_adc_to_value(adc_value);
}

//================================================
// 温度读取任务 (DS18B20)
//================================================
void temp_mainloop(void)
{
    if(!f_100ms_dht11) return;
    f_100ms_dht11 = 0;
    
    EA = 0; // 【关键保护】屏蔽总中断，防止定时器中断撕裂1-Wire严格时序
    temp = ds18b20_read_temperture(); // DS18B20读取纯整数温度值
    EA = 1; // 恢复总中断
}

//================================================
// LCD界面刷新任务
//================================================
void state_mainloop(void)
{
    static u8 last_run_state = 0xFF;
    static u16 last_ph = 0xFFFF, last_temp = 0xFFFF;
    static u16 last_ph_set = 0xFFFF, last_temp_set = 0xFFFF;
    static u16 last_adc = 0xFFFF;

    if(!f_100ms) return;
    f_100ms = 0;

    if(run_state != last_run_state)
    {
        last_run_state = run_state;
        
        LCD_ShowString(1,1,"                ");
        LCD_ShowString(2,1,"                ");
        
        // 界面切换时，强行重置所有记录值，确保立即刷新数字
        last_ph = 0xFFFF; 
        last_temp = 0xFFFF; 
        last_ph_set = 0xFFFF;
        last_temp_set = 0xFFFF;
        last_adc = 0xFFFF;

        if(run_state == 0)
        {
            LCD_ShowString(1,1,"T:");
            LCD_ShowString(2,1,"PH:");
        }
        else if(run_state == 1) LCD_ShowString(1,1,"TSET:");
        else if(run_state == 2) LCD_ShowString(1,1,"PHSET:");
    }

    switch(run_state)
    {
        case 0:
            if(temp != last_temp) { last_temp = temp; LCD_ShowNum(1,3,temp,2); } // 【已修正】纯整数温度改为显示2位数
            if(ph != last_ph || adc_value != last_adc)
            {
                last_ph = ph;
                last_adc = adc_value;
                lcd_show_ph_value(2,4,ph);
                lcd_show_voltage(2,9,adc_value);
            }
            break;

        case 1:
            if(t_set != last_temp_set) { last_temp_set = t_set; LCD_ShowNum(1,6,t_set,3); }
            break;

        case 2:
            if(ph_set != last_ph_set) { last_ph_set = ph_set; lcd_show_ph_value(1,7,ph_set); }
            break;
    }
}

//================================================
// 按键处理任务
//================================================
void key_mainloop(void)
{
    if(!f_20ms_key) return;
    f_20ms_key = 0;
    
    key_proc();
    if(!key_code) return;

    switch(key_code)
    {
        case S13: // 切换按键
            if(run_state != 3) { if(++run_state > 2) run_state = 0; }
            else { run_state = 0; }
            break;

        case S14: // 加按键
            if(run_state >= 1 && run_state <= 2)
            {
                if(run_state == 1 && t_set < 100) { t_set++; }       // 温度最大设为 100
                else if(run_state == 2 && ph_set < 140) { ph_set++; } // pH最大 14.0
            }
            break;

        case S15: // 减按键
            if(run_state >= 1 && run_state <= 2)
            {
                if(run_state == 1 && t_set > 0) { t_set--; }
                else if(run_state == 2 && ph_set > 0) { ph_set--; }
            }
            break;
    }
    key_code = 0;
}

//================================================
// WiFi 上传任务 (状态机架构)
//================================================
void wifi_mainloop(void)
{
    if(!f_100ms_wifi) return;
    f_100ms_wifi = 0;
    wifi_timer++;

    switch(wifi_state)
    {
        case 0: // 复位模块 (1.8s)
            if(wifi_timer == 3) UART_SendString("AT+RST\r\n");
            if(wifi_timer >= 18) { wifi_state = 1; wifi_timer = 0; }
            break;

        case 1: // 连接WiFi (5.5s)
            if(wifi_timer == 1)
            {
                UART_SendString("AT+CWJAP=\"");
                UART_SendString(WIFI_NAME);
                UART_SendString("\",\"");
                UART_SendString(WIFI_PWD);
                UART_SendString("\"\r\n");
            }
            if(wifi_timer >= 55) { wifi_state = 2; wifi_timer = 0; }
            break;

        case 2: // 连接巴法云 TCP 端口 (1.5s)
            if(wifi_timer == 1) UART_SendString("AT+CIPSTART=\"TCP\",\"bemfa.com\",8344\r\n");
            if(wifi_timer >= 15) { wifi_state = 3; wifi_timer = 0; }
            break;

        case 3: // 循环上传数据
            if(wifi_timer == 10)
            {
                // 【已修正】温度去掉小数点减少2字节，基础纯字符串长度由 39 变为 37
                u8 len = 37 + (sizeof(BEMFA_UID)-1) + (sizeof(BEMFA_TOPIC)-1);
                
                UART_SendString("AT+CIPSEND=");
                UART_SendInt(len);
                UART_SendString("\r\n");
            }

            if(wifi_timer == 15)
            {
                UART_SendString("cmd=2&uid=");
                UART_SendString(BEMFA_UID);
                UART_SendString("&topic=");
                UART_SendString(BEMFA_TOPIC);
                
                UART_SendString("&msg=T:");
                UART_SendTemp_Fixed(temp);  // 发送固定3位数的纯整数温度（如 028）
                
                UART_SendString(",PH:");    // 【已修正】严格去除多余空格，实现长度绝对对齐
                UART_SendPH_Fixed(ph);      // 发送固定4位数的pH（如 08.3）
                
                UART_SendString("\r\n");
            }

            if(wifi_timer >= 50) wifi_timer = 0; // 每5秒循环上传一次
            break;
    }
}

//================================================
// 串口初始化
//================================================
void Uart1_Init(void)
{
    SCON = 0x50;
    TMOD &= 0x0F;
    TMOD |= 0x20;
    TL1 = 0xFD; // 9600波特率 (11.0592MHz晶振)
    TH1 = 0xFD;
    ET1 = 0;
    TR1 = 1;
}

//================================================
// 防卡死串口基础发送
//================================================
void UART_SendString(char *str)
{
    u16 timeout;
    while(*str != '\0')
    {
        SBUF = *str;
        timeout = 0;
        while(!TI && timeout < 50000) timeout++;
        TI = 0;
        str++;
    }
}

void UART_SendInt(u16 num)
{
    char buf[6];
    u8 i = 0;
    u16 timeout;
    if(num == 0) { UART_SendString("0"); return; }
    while(num > 0) { buf[i++] = (num % 10) + '0'; num /= 10; }
    while(i > 0)
    {
        SBUF = buf[--i];
        timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
    }
}

//================================================
// 【已修正】定长发送温度 (格式: xxx，例如 028) -> 固定占3个字符
//================================================
void UART_SendTemp_Fixed(u16 t)
{
    u16 timeout;
    SBUF = '0' + (t / 100) % 10;  timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
    SBUF = '0' + (t / 10) % 10;   timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
    SBUF = '0' + (t % 10);        timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
}

//================================================
// 定长发送pH值 (格式: xx.x，例如 07.0) -> 固定占4个字符
//================================================
void UART_SendPH_Fixed(u16 p)
{
    u16 timeout;
    SBUF = '0' + (p / 100) % 10; timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
    SBUF = '0' + (p / 10) % 10;  timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
    SBUF = '.';                  timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
    SBUF = '0' + (p % 10);       timeout = 0; while(!TI && timeout < 50000) timeout++; TI = 0;
}

//================================================
// pH 传感器算法函数
//================================================
u16 ph_read_adc_average(void)
{
    u8 i;
    unsigned long sum = 0;

    xpt2046_read_adc_value(PH_ADC_CMD); // 假读一次丢弃
    for(i=0; i<PH_SAMPLE_COUNT; i++)
    {
        sum += xpt2046_read_adc_value(PH_ADC_CMD);
        delay_ms(2);
    }
    return (u16)(sum / PH_SAMPLE_COUNT);
}

u16 ph_adc_to_value(u16 adc)
{
    u16 voltage_mv;
    long delta_mv;
    long ph_value_x10;

    voltage_mv = (u16)((unsigned long)adc * PH_VREF_MV / 4095UL);
    delta_mv = (long)voltage_mv - PH_CAL_MV;
    ph_value_x10 = PH_CAL_X10 - ((PH_SLOPE_MV_X10 * delta_mv) / 10000L);

    if(ph_value_x10 < 0) ph_value_x10 = 0;
    if(ph_value_x10 > 140) ph_value_x10 = 140;

    return (u16)ph_value_x10;
}

//================================================
// LCD 格式化显示工具
//================================================
void lcd_show_ph_value(u8 line, u8 column, u16 value)
{
    u8 integer_part;
    u8 decimal_part;

    integer_part = value / 10;
    decimal_part = value % 10;

    if(integer_part >= 10)
    {
        LCD_ShowNum(line, column, integer_part, 2);
    }
    else
    {
        LCD_ShowChar(line, column, ' ');
        LCD_ShowNum(line, column+1, integer_part, 1);
    }
    LCD_ShowChar(line, column+2, '.');
    LCD_ShowNum(line, column+3, decimal_part, 1);
}

void lcd_show_voltage(u8 line, u8 column, u16 adc)
{
    u16 voltage_mv;
    voltage_mv = (u16)((unsigned long)adc * PH_VREF_MV / 4095UL);

    LCD_ShowNum(line, column, voltage_mv / 1000, 1);
    LCD_ShowChar(line, column+1, '.');
    LCD_ShowNum(line, column+2, (voltage_mv % 1000) / 100, 1);
    LCD_ShowNum(line, column+3, (voltage_mv % 100) / 10, 1);
    LCD_ShowChar(line, column+4, 'V');
}