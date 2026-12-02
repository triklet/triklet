// A step that cannot go on: what was seen, and what the user does next.
export class StepError extends Error {
    constructor(message, advice) {
        super(message);
        this.advice = advice;
    }
}

export const POWER_CYCLE = 'Unplug the USB cable and the battery, wait a few seconds, plug back in, then start again.';
