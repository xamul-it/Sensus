# Changes

Each version says what it was tried on: a car with its IHU version, or the simulator only.

## 0.1.2-beta, simulator only

- A "Copy logs to USB" button copies the app's log files to every USB stick (nothing is deleted).

## 0.1.1-beta, simulator only

- Category 3 (Altro) instead of 0 (Navigazione): units did not list an app of category 0 in the car's menu.
- The launch no longer stops the page while QtArbiter answers (it waited up to 15 s): the request runs in a thread, the button is dimmed meanwhile, and the page says when Radio Lab accepted the request.
- Tests for the launch screen: the states, a tap while a request is pending, full screen, and a unit without QtArbiter.

## 0.1.0-beta, not released

- The first version. Simulator only.
