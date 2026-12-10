.syntax unified
#ifdef STM32F103xB
.cpu cortex-m3
#else
.cpu cortex-m4
#endif
.thumb

.section .isr_vector,"a",%progbits
.global g_pfnVectors
g_pfnVectors:
    .word _estack
    .word Reset_Handler
    .word Default_Handler /* NMI */
    .word Default_Handler /* HardFault */
    .word Default_Handler /* MemManage */
    .word Default_Handler /* BusFault */
    .word Default_Handler /* UsageFault */
    .word 0, 0, 0, 0
    .word Default_Handler /* SVCall */
    .word Default_Handler /* DebugMonitor */
    .word 0
    .word Default_Handler /* PendSV */
    .word Default_Handler /* SysTick */
#ifdef STM32F103xB
    .rept 43
    .word Default_Handler
    .endr
#else
    .rept 28
    .word Default_Handler
    .endr
    .word TIM2_IRQHandler
#ifdef F401_LED_PWM
    .word TIM3_IRQHandler
    .rept 55
#else
    .rept 56
#endif
    .word Default_Handler
    .endr
#endif

.section .text.Reset_Handler,"ax",%progbits
.global Reset_Handler
.type Reset_Handler,%function
.thumb_func
Reset_Handler:
    cpsid i
    ldr r0, =_sidata
    ldr r1, =_sdata
    ldr r2, =_edata
1:
    cmp r1, r2
    bcs 2f
    ldr r3, [r0], #4
    str r3, [r1], #4
    b 1b
2:
    ldr r1, =_sbss
    ldr r2, =_ebss
    movs r3, #0
3:
    cmp r1, r2
    bcs 4f
    str r3, [r1], #4
    b 3b
4:
#ifdef STM32F103xB
    bl SystemInit
#endif
    bl main
5:
    b 5b
.size Reset_Handler, .-Reset_Handler

.section .text.Default_Handler,"ax",%progbits
.global Default_Handler
.type Default_Handler,%function
.thumb_func
Default_Handler:
    b .
.size Default_Handler, .-Default_Handler

.section .note.GNU-stack,"",%progbits
