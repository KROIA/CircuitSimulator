// Star-delta with logic timers (T-209): start S1 and stop S0 (NC) on the digital inputs K4 and K5, the RS flip-flop K7
// (reset dominant) holds the run, the on-delay timer K8 (3 s) changes from star (K2) to delta (K3); the digital outputs
// K11 to K13 drive the coils of K1, K2 and K3, which are interlocked by NC auxiliary contacts. 16 checks, 23 points.
test.name('Star then delta');
const reach = 0.05;	// a contactor pulls in within this after its output switched (pull-in delay 15 ms)

// The motor protection switch Q0 starts switched off; a click switches it on (and the control supply through its aux contact).
press('Q0.switchManual', 0.01);
wait(0.05);
test.expect('Q0.closed', true, {label: 'Q0 on'});
test.expect('K1.output', false, {label: 'K1 off at start'});

// Start: line contactor K1 and star contactor K2 pull in, the motor runs in star.
set('S1.switchManual', true);
const started = now();
waitUntil('K1.output', true, reach, {label: 'S1 starts K1', points: 2});
waitUntil('K2.output', true, reach, {label: 'K2 star', points: 2});
wait(0.1);
set('S1.switchManual', false);
wait(0.1);
test.expect('M1.mode', 'star', {label: 'motor in star', points: 2});
test.expect('K1.output', true, {label: 'self-hold (RS)', points: 2});

// The change-over 3 s after the start: K2 drops first, then K3 pulls in (interlock).
wait(started + 2.9 - now());
test.expect('K2.output', true, {label: 'still star at 2.9 s'});
test.expect('K3.output', false, {label: 'no delta before 3 s'});
waitUntil('K2.output', false, 0.2, {label: 'K2 drops at 3 s', points: 1});
const starOff = now();
waitUntil('K3.output', true, reach, {label: 'K3 delta', points: 2});
test.check('K3 pulls in only after K2 dropped', now() > starOff, {points: 2});
wait(0.1);
test.expect('M1.mode', 'delta', {label: 'motor in delta', points: 2});
test.expect('K1.output', true, {label: 'K1 stays on in delta'});

// Stop: S0 switches everything off.
press('S0.switchManual', 0.1);
wait(0.1);
test.expect('K1.output', false, {label: 'S0 stops K1'});
test.expect('K3.output', false, {label: 'S0 stops K3'});
test.expect('M1.on', false, {label: 'M1 stops'});
