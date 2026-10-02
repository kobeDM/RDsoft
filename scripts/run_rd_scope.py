#!/usr/bin/env python3

import argparse

import libm2k
import matplotlib.pyplot as plt


def arg_parser():
    parser = argparse.ArgumentParser(description="Live oscilloscope view of the ADALM2000 inputs (no data is saved)")
    parser.add_argument("-r", "--sampling-rate", type=float, default=10000000, help="Sampling rate (Hz)")
    parser.add_argument("-n", "--sampling-num", type=int, default=1024, help="Samples per acquisition")
    parser.add_argument("-d", "--dynamic-range", type=int, default=1, choices=[0, 1], help="0: +/-25V, 1: +/-2.5V")
    args = parser.parse_args()
    return args


def open_analog_in(sampling_rate, dynamic_range):
    ctx = libm2k.m2kOpen()
    if not ctx:
        raise RuntimeError("No ADALM2000 device available/connected to your PC.")

    ctx.calibrateADC()

    ain = ctx.getAnalogIn()
    ain.setVerticalOffset(libm2k.ANALOG_IN_CHANNEL_1, 0)
    ain.setVerticalOffset(libm2k.ANALOG_IN_CHANNEL_2, 0)

    ain.enableChannel(0, True)
    ain.enableChannel(1, True)
    ain.setSampleRate(sampling_rate)
    range_enum = libm2k.PLUS_MINUS_25V if dynamic_range == 0 else libm2k.PLUS_MINUS_2_5V
    ain.setRange(libm2k.ANALOG_IN_CHANNEL_1, range_enum)
    ain.setRange(libm2k.ANALOG_IN_CHANNEL_2, range_enum)

    # Free-run: always trigger, so acquisition never waits for an edge.
    trig = ain.getTrigger()
    trig.setAnalogMode(0, libm2k.ALWAYS)
    trig.setAnalogMode(1, libm2k.ALWAYS)

    return ctx, ain


def run_scope(sampling_rate, sampling_num, dynamic_range):
    ctx, ain = open_analog_in(sampling_rate, dynamic_range)

    fig, ax = plt.subplots()
    clocks = list(range(sampling_num))
    (line_ch1,) = ax.plot(clocks, [0] * sampling_num, label="CH1")
    (line_ch2,) = ax.plot(clocks, [0] * sampling_num, label="CH2")
    ax.set_xlabel("Clock")
    ax.set_ylabel("ADC counts")
    ax.set_xlim(0, sampling_num - 1)
    ax.set_ylim(-2048, 2048)
    ax.legend(loc="upper right")
    ax.set_title("ADALM2000 live waveform (CH1/CH2)")
    plt.ion()
    plt.show()

    try:
        while plt.fignum_exists(fig.number):
            ain.startAcquisition(sampling_num)
            data = ain.getSamplesRaw(sampling_num)
            ain.stopAcquisition()

            line_ch1.set_ydata(data[0])
            line_ch2.set_ydata(data[1])
            fig.canvas.draw_idle()
            fig.canvas.flush_events()
    except KeyboardInterrupt:
        pass
    finally:
        libm2k.contextClose(ctx)


def main():
    args = arg_parser()
    run_scope(args.sampling_rate, args.sampling_num, args.dynamic_range)


if __name__ == "__main__":
    main()
