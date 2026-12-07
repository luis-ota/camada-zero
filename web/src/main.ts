import { checkSupport, createKernel, domCodeToLinux } from "unkernel";
import { createAudioOut } from "unkernel/web";

const canvas = document.getElementById("screen") as HTMLCanvasElement;
const ctx = canvas.getContext("2d")!;
const overlay = document.getElementById("overlay") as HTMLDivElement;
const overlayTitle = document.getElementById("overlay-title") as HTMLDivElement;
const overlayMsg = document.getElementById("overlay-msg") as HTMLDivElement;
const statusLine = document.getElementById("status-line") as HTMLDivElement;

const btnPlay = document.getElementById("btn-play") as HTMLButtonElement;
const btnDemo = document.getElementById("btn-demo") as HTMLButtonElement;
const btnSound = document.getElementById("btn-sound") as HTMLButtonElement;
const btnFullscreen = document.getElementById("btn-fullscreen") as HTMLButtonElement;
const btnPointer = document.getElementById("btn-pointer") as HTMLButtonElement;

let audioOut: ReturnType<typeof createAudioOut> | null = null;
let muted = false;

function setStatus(text: string, cls: "ok" | "warn" | "err" | "" = "") {
  statusLine.textContent = text;
  statusLine.className = `status ${cls}`.trim();
}

async function initSupportCheck() {
  try {
    const support = await checkSupport();
    if (!support.ok) {
      overlayTitle.textContent = "Browser Not Supported";
      overlayMsg.textContent = `Requires WebAssembly JSPI (Chrome/Edge 137+, Firefox 153+, Safari 27+): ${support.problems.join("; ")}`;
      overlayMsg.className = "status err";
      btnPlay.disabled = true;
      btnDemo.disabled = true;
      setStatus("JSPI unsupported in this browser", "err");
    }
  } catch (err) {
    console.warn("checkSupport failed:", err);
  }
}

async function bootGame(autodemo: boolean) {
  btnPlay.disabled = true;
  btnDemo.disabled = true;
  overlayTitle.textContent = "Downloading & booting Camada Zero...";
  overlayMsg.textContent = "Fetching native aarch64 binary and unkernel.wasm";
  overlayMsg.className = "status";
  setStatus("Fetching binary...", "warn");

  try {
    const binResp = await fetch("./camada-zero-unkernel");
    if (!binResp.ok) {
      throw new Error(`Failed to fetch ./camada-zero-unkernel (${binResp.status})`);
    }
    const binBytes = new Uint8Array(await binResp.arrayBuffer());

    audioOut = createAudioOut({
      onChange: (state) => {
        if (state === "waiting") {
          btnSound.textContent = "Sound: Click to Enable";
        } else {
          btnSound.textContent = muted ? "Sound: Muted" : "Sound: On";
        }
      },
    });
    btnSound.disabled = false;

    const targetCpus = window.crossOriginIsolated
      ? Math.min(2, Math.max(1, navigator.hardwareConcurrency || 2))
      : 1;

    const baseOpts = {
      cpus: targetCpus,
      display: { width: 640, height: 480 },
      sound: audioOut,
      mounts: {
        "/app": {
          "camada-zero": binBytes,
        },
      },
      onProgress: (p: { stage: string }) => {
        setStatus(`Booting: ${p.stage}`, "warn");
      },
    };

    let vm;
    try {
      vm = await createKernel({ ...baseOpts, worker: true });
    } catch {
      vm = await createKernel({ ...baseOpts, cpus: 1, worker: false });
    }

    await vm.exec("chmod", ["+x", "/app/camada-zero"]);
    await vm.exec("mkdir", ["-p", "/tmp/cz-save"]);

    const args = ["--save-dir", "/tmp/cz-save"];
    if (autodemo) {
      args.push("--autodemo", "30");
    }

    const proc = await vm.spawn("/app/camada-zero", args, { pty: false });
    proc.stdout.pipeTo(new WritableStream({
      write(chunk) {
        console.debug(new TextDecoder().decode(chunk));
      },
    })).catch(() => {});
    proc.stderr.pipeTo(new WritableStream({
      write(chunk) {
        console.debug(new TextDecoder().decode(chunk));
      },
    })).catch(() => {});

    overlay.classList.add("hidden");
    btnPointer.disabled = false;
    const activeCpus = vm.stats().cpus || 1;
    setStatus(
      autodemo
        ? `Running Autodemo (${activeCpus} CPU${activeCpus > 1 ? "s" : ""})`
        : `Running (${activeCpus} CPU${activeCpus > 1 ? "s" : ""})`,
      "ok"
    );

    const resumeAudio = () => {
      audioOut?.resume();
    };

    const sendKey = (code: string, down: boolean) => {
      const linuxKey = domCodeToLinux(code);
      if (linuxKey && vm.evdev?.keyboardOpen) {
        vm.evdev.key(linuxKey, down);
      }
    };

    window.addEventListener("keydown", (e) => {
      resumeAudio();
      if (["Space", "ArrowUp", "ArrowDown", "ArrowLeft", "ArrowRight", "Tab"].includes(e.code)) {
        e.preventDefault();
      }
      sendKey(e.code, true);
    });

    window.addEventListener("keyup", (e) => {
      sendKey(e.code, false);
    });

    canvas.addEventListener("click", () => {
      resumeAudio();
      if (document.pointerLockElement !== canvas) {
        canvas.requestPointerLock?.();
      }
    });

    canvas.addEventListener("contextmenu", (e) => e.preventDefault());

    window.addEventListener("mousemove", (e) => {
      if (document.pointerLockElement === canvas && vm.evdev?.mouseOpen) {
        vm.evdev.move(e.movementX, e.movementY);
      }
    });

    canvas.addEventListener("mousedown", (e) => {
      resumeAudio();
      if (vm.evdev?.mouseOpen) {
        const btn = e.button === 2 ? 273 : 272; /* BTN_RIGHT / BTN_LEFT */
        vm.evdev.button(btn, true);
      }
    });

    window.addEventListener("mouseup", (e) => {
      if (vm.evdev?.mouseOpen) {
        const btn = e.button === 2 ? 273 : 272;
        vm.evdev.button(btn, false);
      }
    });

    canvas.addEventListener("wheel", (e) => {
      if (vm.evdev?.mouseOpen) {
        vm.evdev.wheel(e.deltaY > 0 ? -1 : 1);
      }
    }, { passive: true });

    document.querySelectorAll<HTMLButtonElement>(".touch-btn[data-key]").forEach((btn) => {
      const code = btn.dataset.key!;
      const down = (ev: Event) => {
        ev.preventDefault();
        resumeAudio();
        sendKey(code, true);
      };
      const up = (ev: Event) => {
        ev.preventDefault();
        sendKey(code, false);
      };
      btn.addEventListener("pointerdown", down);
      btn.addEventListener("pointerup", up);
      btn.addEventListener("pointercancel", up);
      btn.addEventListener("pointerleave", up);
    });

    let running = true;
    proc.ended.then((res) => {
      running = false;
      setStatus(`Exited (${res.type === "exit" ? res.code : res.type})`, "warn");
      overlay.classList.remove("hidden");
      overlayTitle.textContent = "Camada Zero Exited";
      overlayMsg.textContent = "Click Play to restart.";
      btnPlay.disabled = false;
      btnDemo.disabled = false;
    });

    let cachedImg: ImageData | null = null;
    const renderLoop = () => {
      if (!running) return;
      const frame = vm.frame();
      if (frame) {
        if (!cachedImg || cachedImg.width !== frame.width || cachedImg.height !== frame.height) {
          cachedImg = ctx.createImageData(frame.width, frame.height);
        }
        cachedImg.data.set(frame.data);
        ctx.putImageData(cachedImg, 0, 0);
      }
      requestAnimationFrame(renderLoop);
    };
    requestAnimationFrame(renderLoop);
  } catch (err) {
    const msg = err instanceof Error ? err.message : String(err);
    overlayTitle.textContent = "Boot Error";
    overlayMsg.textContent = msg;
    overlayMsg.className = "status err";
    setStatus(msg, "err");
    btnPlay.disabled = false;
    btnDemo.disabled = false;
  }
}

btnPlay.addEventListener("click", () => bootGame(false));
btnDemo.addEventListener("click", () => bootGame(true));

btnSound.addEventListener("click", () => {
  if (!audioOut) return;
  audioOut.resume();
  muted = !muted;
  audioOut.muted = muted;
  btnSound.textContent = muted ? "Sound: Muted" : "Sound: On";
});

btnFullscreen.addEventListener("click", () => {
  canvas.requestFullscreen?.();
});

btnPointer.addEventListener("click", () => {
  canvas.requestPointerLock?.();
});

initSupportCheck();
