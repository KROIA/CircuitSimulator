// Grading fixture (T-205): a test that never ends; the wall time limit (--timeout) cuts it and the submission scores 0.
test.name('looping');
test.expect('P1.on', false, {label: 'off at start'});
let turns = 0;
while (true)
	turns++;
