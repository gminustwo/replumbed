"""Processes that work beside this one: Pool is concurrent.futures' ProcessPoolExecutor. Android's Python has none (the system has no
semaphores for it); there Pool gives its jobs to copies of this program that wait for them at a pipe, NSMB_WORKERS in all for every Pool (4
unless it says otherwise: each takes some hundred MB)."""
import os
import sys

try:
    from _multiprocessing import SemLock  # noqa: F401
    REAL = 'NSMB_WORKERS' not in os.environ             # (tests: the other one here too)
except ImportError:
    REAL = False

if REAL:
    from concurrent.futures import ProcessPoolExecutor as Pool  # noqa: F401
else:
    import importlib
    import pickle
    import queue
    import struct
    import subprocess
    import threading
    import time
    import traceback
    from concurrent.futures import Future

    JOBS, STARTED, LOCK = queue.Queue(), [0], threading.Lock()

    MOST = int(os.environ.get('NSMB_WORKER_MB', 200))   # a worker that has had more than this is replaced after its job: it would keep it

    def memory():
        """The most that this process has had, in MB (0: not known)."""
        try:
            with open('/proc/self/status') as f:
                return next(int(line.split()[1]) for line in f if line.startswith('VmHWM')) >> 10
        except (OSError, StopIteration):
            return 0

    def write(f, what):
        data = pickle.dumps(what, 5)
        f.write(struct.pack('<Q', len(data)))
        f.write(data)
        f.flush()

    def read(f):
        head = f.read(8)
        if len(head) < 8:
            raise EOFError('a process that worked beside this one ended')
        return pickle.loads(f.read(struct.unpack('<Q', head)[0]))

    class Worker:
        def __init__(self):
            main = getattr(sys.modules['__main__'], '__file__', '') or ''
            command = [sys.executable, '--worker'] if getattr(sys, 'frozen', False) else \
                [sys.executable, '-s', '-B', '-c', 'import sys; sys.path[:] = %r; import workers; workers.serve(%r)'
                 % (sys.path, os.path.splitext(os.path.basename(main))[0])]
            self.p = subprocess.Popen(command, stdin=subprocess.PIPE, stdout=subprocess.PIPE)

        def do(self, *job):
            write(self.p.stdin, job)
            return read(self.p.stdout)

        def end(self):
            self.p.stdin.close()
            self.p.wait()

    def hand_out():
        """A thread for each worker: job after job."""
        worker = None
        while True:
            future, f, args = JOBS.get()
            if not future.set_running_or_notify_cancel():
                continue
            for last in (False, True):                  # (the system may end one that takes too much memory: once more then)
                try:
                    worker = worker or Worker()
                    ok, value, full = worker.do(f, args)
                    if full:
                        worker.end()
                        worker = None
                    break
                except (EOFError, OSError) as e:
                    if worker:                          # (None: it could not be started)
                        worker.p.kill()
                        worker.p.wait()
                    worker, ok, value = None, False, e
                except Exception as e:                  # (the job can't be sent)
                    ok, value = False, e
                    break
            future.set_result(value) if ok else future.set_exception(value)
            del future, f, args, value

    def serve(main):
        """What a worker does."""
        jobs, answers = os.fdopen(os.dup(0), 'rb'), os.fdopen(os.dup(1), 'wb')
        os.dup2(2, 1)
        if main not in ('', '-c'):                      # (functions of the program itself are found by its name)
            sys.modules['__main__'] = importlib.import_module(main)
        while True:
            try:
                f, args = read(jobs)
            except EOFError:
                return
            since = time.time()
            try:
                answer = True, f(*args)
            except Exception as e:
                traceback.print_exc()
                answer = False, RuntimeError(' '.join(str(e).split()) or type(e).__name__)
            most = memory()
            if time.time() - since > 5:
                print('%s.%s: %.1f s, %d MB' % (f.__module__, f.__name__, time.time() - since, most), file=sys.stderr, flush=True)
            write(answers, (*answer, most > MOST))
            del f, args, answer

    class Pool:
        def __init__(self, count=None):
            self.futures = []

        def submit(self, f, *args):
            future = Future()
            self.futures.append(future)
            JOBS.put((future, f, args))
            with LOCK:
                if STARTED[0] < int(os.environ.get('NSMB_WORKERS', 4)):
                    STARTED[0] += 1
                    threading.Thread(target=hand_out, daemon=True).start()
            return future

        def map(self, f, *many):
            futures = [self.submit(f, *args) for args in zip(*many)]
            return (x.result() for x in futures)

        def __enter__(self):
            return self

        def __exit__(self, kind, *_):
            for x in self.futures:
                x.cancel() if kind else x.exception()
