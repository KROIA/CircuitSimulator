// Logic-controlled contactor (M6 done-when, T-208): start S1 and stop S2 (NC) on the digital inputs K1 and K2, the RS
// flip-flop K4 (reset dominant) holds the contactor Q1 on through the digital output K6, the on-delay timer K5 (2 s)
// lights P1 "running" through K7. 12 checks, 16 points.
test.name('Start and stop');
const step = 0.001;		// the simulation step (1 ms)
const pullIn = 0.015;	// the pull-in delay of the contactor coil Q1

// The motor protection switch Q0 starts switched off; a click switches it on.
press('Q0.switchManual', 0.01);
wait(0.05);
test.expect('Q0.closed', true, {label: 'Q0 on'});
test.expect('Q1.output', false, {label: 'Q1 off at start'});

// Start: S1 pulls Q1 in within 2 steps (the button, the digital output) and its pull-in delay; the motor runs.
set('S1.switchManual', true);
const pressed = now();
waitUntil('Q1.output', true, 2 * step + pullIn, {label: 'S1 starts Q1', points: 2});
wait(0.01);
test.expect('M1.on', true, {label: 'M1 runs'});
set('S1.switchManual', false);
wait(0.2);
test.expect('Q1.output', true, {label: 'self-hold', points: 2});

// P1 "running" lights 2 s after the coil of Q1 is energised (the press + 2 steps), within one step.
wait(pressed + 2 * step + 2 - step - now());
test.expect('P1.on', false, {label: 'P1 not before 2 s'});
wait(2 * step);
test.expect('P1.on', true, {label: 'P1 at 2 s'});

// Stop: S2 switches both off.
press('S2.switchManual', 0.1);
wait(0.1);
test.expect('Q1.output', false, {label: 'S2 stops Q1'});
test.expect('P1.on', false, {label: 'S2 stops P1'});
test.expect('M1.on', false, {label: 'M1 stops'});

// Start and stop pressed together: stop wins (reset dominant); Q1 never pulls in while S2 is pressed.
const together = now();
set('S1.switchManual', true);
set('S2.switchManual', true);
wait(0.2);
test.expect('Q1.output', false, {label: 'stop dominant', points: 2});
const released = now();
set('S1.switchManual', false);
set('S2.switchManual', false);
wait(0.1);
test.expectNever('Q1.output', true, {from: together, to: released, label: 'Q1 never on while S2 is pressed', points: 2});
