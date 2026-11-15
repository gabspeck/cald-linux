"""Cancellable background work with per-channel stale-response suppression."""

from concurrent.futures import ThreadPoolExecutor
import threading


class Cancelled(Exception):
    pass


def check_cancelled(event):
    if event is not None and event.is_set():
        raise Cancelled("Operation cancelled")


class Jobs:
    def __init__(self, *, workers=3):
        self.executor = ThreadPoolExecutor(max_workers=workers, thread_name_prefix="cald")
        self.lock = threading.RLock()
        self.channels = {}
        self.sequence = 0

    def submit(self, channel, function, completed):
        with self.lock:
            if channel in self.channels:
                self.channels[channel][1].set()
            self.sequence += 1
            request = self.sequence
            event = threading.Event()
            self.channels[channel] = (request, event)
        def run():
            try:
                check_cancelled(event)
                value = function(event)
                check_cancelled(event)
                completed(channel, request, value, None)
            except Exception as error:
                if not event.is_set():
                    completed(channel, request, None, error)
        future = self.executor.submit(run)
        return request, future

    def current(self, channel, request):
        with self.lock:
            state = self.channels.get(channel)
            return bool(state and state[0] == request and not state[1].is_set())

    def cancel(self, channel):
        with self.lock:
            if channel in self.channels:
                self.channels[channel][1].set()

    def close(self):
        with self.lock:
            for _, event in self.channels.values():
                event.set()
        # Wait for running jobs: they check cancellation, and a job finishing
        # after its owner is deleted would emit into a destroyed Qt object.
        self.executor.shutdown(wait=True, cancel_futures=True)
