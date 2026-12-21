#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-2.0-or-later
"""Writes a GOW3_FLY_ROUTE file (the scripted free-camera flight, src/runtime_pad.c).

A square spiral around the start: each leg is flown straight ahead at --speed, then the camera turns 90
degrees; legs grow by --step seconds every two corners, so the camera sweeps out from the player. A little
pitch wobble and a look-around at every corner show the level's walls and ceilings, not just the floor.
Line format: seconds right up forward yaw_rate(rad/s) pitch_rate(rad/s) speed(units/s).

  python tools/fly_route.py --legs 16 --leg 8 --step 6 --speed 8 > tools/fly-routes/spiral.route
"""
import argparse
import math


def main():
    parser = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    parser.add_argument('--legs', type=int, default=16, help='straight legs')
    parser.add_argument('--leg', type=float, default=8.0, help='seconds of the first leg')
    parser.add_argument('--step', type=float, default=6.0, help='seconds added every second leg')
    parser.add_argument('--speed', type=float, default=8.0, help='units per second')
    parser.add_argument('--turn', type=float, default=3.0, help='seconds a 90 degree turn takes')
    args = parser.parse_args()
    print('# square spiral: legs %d, first leg %.0f s, +%.0f s every second leg, %.0f units/s' %
          (args.legs, args.leg, args.step, args.speed))
    print('# seconds right up forward yaw_rate pitch_rate speed')
    quarter = math.pi / 2
    print('3 0 0 0 0 0 %g          # settle' % args.speed)
    for i in range(args.legs):
        seconds = args.leg + args.step * (i // 2)
        half = seconds / 2
        print('%g 0 0 1 0 %.3f %g     # leg %d, looking slightly down then up' % (half, 0.05, args.speed, i + 1))
        print('%g 0 0 1 0 %.3f %g' % (seconds - half, -0.05, args.speed))
        print('%g 0 0 0 %.4f 0 %g     # corner: turn 90 degrees' % (args.turn, quarter / args.turn, args.speed))
        print('2 0 0 0 0 0.2 %g       # look up' % args.speed)
        print('2 0 0 0 0 -0.2 %g      # and back' % args.speed)


if __name__ == '__main__':
    main()
