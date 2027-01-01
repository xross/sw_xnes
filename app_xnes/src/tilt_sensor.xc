#if XNES_TILT
#include <stdint.h>
#include <i2c.h>
#include <print.h>
#include <timer.h>
#include <xs1.h>

#define MPU6050_ADDRESS 0x68
#define MPU6050_ID 0x68
#define MPU6500_ID 0x70
#define MPU6050_WHO_AM_I 0x75
#define MPU6050_PWR_MGMT_1 0x6b
#define MPU6050_SMPLRT_DIV 0x19
#define MPU6050_ACCEL_XOUT_H 0x3b

static int read_registers(client i2c_master_if i2c, uint8_t reg, uint8_t data[count],
                          unsigned count)
{
    uint8_t address[] = {reg};
    size_t sent;
    if (i2c.write(MPU6050_ADDRESS, address, 1, sent, 0) != I2C_ACK)
    {
        i2c.send_stop_bit();
        return 0;
    }
    return i2c.read(MPU6050_ADDRESS, data, count, 1) == I2C_ACK;
}

static int start_sensor(client i2c_master_if i2c)
{
    uint8_t id[1];
    if (!read_registers(i2c, MPU6050_WHO_AM_I, id, sizeof id) ||
        (id[0] != MPU6050_ID && id[0] != MPU6500_ID))
    {
        return 0;
    }

    size_t sent;
    uint8_t wake[] = {MPU6050_PWR_MGMT_1, 0x01};
    // 100 Hz, ±2 g. Only the MPU-6500 has a separate accel filter at 0x1d.
    uint8_t settings[] = {MPU6050_SMPLRT_DIV, 9, 3, 0, 0, 3};
    const unsigned length = id[0] == MPU6500_ID ? sizeof settings : sizeof settings - 1;
    if (i2c.write(MPU6050_ADDRESS, wake, sizeof wake, sent, 1) != I2C_ACK ||
        i2c.write(MPU6050_ADDRESS, settings, length, sent, 1) != I2C_ACK)
    {
        return 0;
    }
    // Let the accelerometer settle before the first neutral sample.
    delay_milliseconds(50);
    return id[0];
}

void gamepi_tilt_sensor(client i2c_master_if i2c, chanend samples)
{
    timer sample_timer;
    while (1)
    {
        const int id = start_sensor(i2c);
        if (!id)
        {
            delay_seconds(1);
            continue;
        }
        printstrln(id == MPU6500_ID ? "GamePi13: MPU-6500 detected" : "GamePi13: MPU-6050 detected");
        unsigned next;
        sample_timer :> next;
        while (1)
        {
            next += XS1_TIMER_HZ / 100;
            sample_timer when timerafter(next) :> void;
            uint8_t axes[4];
            if (!read_registers(i2c, MPU6050_ACCEL_XOUT_H, axes, sizeof axes))
            {
                break;
            }
            samples <: ((unsigned)axes[0] << 24) | ((unsigned)axes[1] << 16) |
                        ((unsigned)axes[2] << 8) | (unsigned)axes[3];
        }
        delay_seconds(1);
    }
}
#endif
