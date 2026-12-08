#!/usr/bin/env node
// Persistent MiniMax Bunny Runtime Worker for FoloToy AI Passport BLE Bridge.
// - Official MiniMax ASR (asr-1.0 @ https://api.minimax.cn/v1/speech_to_text) via MINIMAX_API_KEY
// - Preserves user's configured Bunny session & task model (or optional --model override)
// - Pure sequential Session Queue (enqueueMessage when busy — no mid-turn steer or abort)
// - Live streaming deltas + ask_user (questionnaire_requests) option cards

import { randomUUID } from "node:crypto";
import { existsSync, readFileSync, readdirSync, realpathSync } from "node:fs";
import { homedir } from "node:os";
import { dirname, join, resolve } from "node:path";
import readline from "node:readline";

const EVT_PREFIX = "@@BUNNY_EVT@@";
const MINIMAX_ASR_URL = process.env.MINIMAX_ASR_URL || "https://api.minimax.cn/v1/speech_to_text";
const rawStdoutWrite = process.stdout.write.bind(process.stdout);

const writeStderr = (...args) => {
  try {
    process.stderr.write(args.map((x) => (typeof x === "string" ? x : JSON.stringify(x))).join(" ") + "\n");
  } catch {}
};
console.log = writeStderr;
console.info = writeStderr;
console.warn = writeStderr;
console.error = writeStderr;

function emit(obj) {
  try {
    rawStdoutWrite(EVT_PREFIX + JSON.stringify(obj) + "\n");
  } catch {}
}

function detectActiveBuildEnv(dataDir, region) {
  if (process.env.MCODE_ENV) return process.env.MCODE_ENV.trim();
  let bestEnv = "prod";
  let bestExp = 0;
  for (const candidate of ["prod", "staging"]) {
    const stateFile = join(dataDir, "auth", candidate, region, "mcode-public", "auth-state.json");
    if (!existsSync(stateFile)) continue;
    try {
      const st = JSON.parse(readFileSync(stateFile, "utf8"));
      const exp = Number(st?.expiresAtMs || 0);
      if (st?.status === "authenticated" && exp > bestExp) {
        bestExp = exp;
        bestEnv = candidate;
      }
    } catch {}
  }
  return bestEnv;
}

function parseModelSpec(raw) {
  const trimmed = (raw || "").trim();
  if (!trimmed || !trimmed.includes("/")) return null;
  const slash = trimmed.indexOf("/");
  const providerId = trimmed.slice(0, slash).trim();
  const modelId = trimmed.slice(slash + 1).trim();
  if (!providerId || !modelId) return null;
  return { providerId, modelId };
}

function parseArgs(argv) {
  const out = {
    dataDir: join(homedir(), ".minimax"),
    buildEnv: "",
    region: process.env.MAVIS_REGION === "en" ? "en" : "cn",
    model: process.env.MCODE_BUNNY_MODEL || "",
    mcodePkg: "",
  };
  for (let i = 0; i < argv.length; i += 1) {
    const a = argv[i];
    if (a === "--data-dir" && argv[i + 1]) out.dataDir = resolve(argv[++i]);
    else if (a === "--env" && argv[i + 1]) out.buildEnv = argv[++i];
    else if (a === "--region" && argv[i + 1]) out.region = argv[++i];
    else if (a === "--model" && argv[i + 1]) out.model = argv[++i];
    else if (a === "--mcode-pkg" && argv[i + 1]) out.mcodePkg = resolve(argv[++i]);
  }
  if (!out.buildEnv || out.buildEnv === "auto") {
    out.buildEnv = detectActiveBuildEnv(out.dataDir, out.region);
  }
  return out;
}

function findChunk(chunksDir, prefix) {
  const files = readdirSync(chunksDir);
  const hit = files.find((f) => f.startsWith(prefix) && f.endsWith(".js"));
  if (!hit) throw new Error(`Missing chunk ${prefix}*.js in ${chunksDir}`);
  return join(chunksDir, hit);
}

function resolveMcodePkgRoot(preferred) {
  if (preferred && existsSync(join(preferred, "cli.js"))) return preferred;
  const candidates = [
    "/opt/homebrew/lib/node_modules/@minimax/code",
    "/usr/local/lib/node_modules/@minimax/code",
  ];
  for (const dir of candidates) {
    if (existsSync(join(dir, "cli.js"))) return dir;
  }
  for (const bin of ["/opt/homebrew/bin/mcode", "/usr/local/bin/mcode"]) {
    if (existsSync(bin)) {
      const real = realpathSync(bin);
      const dir = dirname(real);
      if (existsSync(join(dir, "chunks"))) return dir;
    }
  }
  throw new Error("Cannot locate @minimax/code package directory.");
}

function resolveMinimaxSubscriptionKey(dataDir) {
  const envKey = (process.env.MINIMAX_API_KEY || "").trim();
  if (envKey) return envKey;

  const cfgPath = join(dataDir, "config.yaml");
  if (!existsSync(cfgPath)) return "";
  const lines = readFileSync(cfgPath, "utf8").split(/\r?\n/);
  let inMmApi = false;
  for (const l of lines) {
    const s = l.trim();
    const ind = l.length - l.trimStart().length;
    if (ind === 0 && s === "minimax_api:") {
      inMmApi = true;
      continue;
    }
    if (inMmApi && ind === 0 && s.endsWith(":")) break;
    if (inMmApi && s.startsWith("apiKey:")) {
      return s.slice(7).trim().replace(/^["']|["']$/g, "");
    }
  }
  return "";
}

async function transcribeWithMinimaxAsr(apiKey, wavPath, lang) {
  if (!apiKey) {
    throw new Error("MINIMAX_API_KEY is not set; export MINIMAX_API_KEY to enable asr-1.0 voice input.");
  }
  if (!existsSync(wavPath)) return "";
  const wavBuf = readFileSync(wavPath);
  const form = new FormData();
  form.append("model", "asr-1.0");
  form.append("response_format", "json");
  form.append("file", new Blob([wavBuf], { type: "audio/wav" }), "voice.wav");

  const resp = await fetch(MINIMAX_ASR_URL, {
    method: "POST",
    headers: {
      Authorization: `Bearer ${apiKey}`,
      language: lang === "en" ? "en" : "zh",
    },
    body: form,
    signal: AbortSignal.timeout(10000),
  });

  const rawText = await resp.text();
  let body = {};
  try {
    body = JSON.parse(rawText);
  } catch {}

  if (!resp.ok) {
    const detail = body?.error?.message || rawText.slice(0, 120) || `HTTP ${resp.status}`;
    throw new Error(`MiniMax ASR error (${resp.status}): ${detail}`);
  }

  const text = String(body?.text || "").trim();
  if (!text || text === "[No speech]" || text === "[no speech]") return "";
  return text;
}

function extractSendToUserPreview(toolCalls) {
  if (!Array.isArray(toolCalls)) return "";
  for (const tc of toolCalls) {
    if (!tc || tc.name !== "send_to_user") continue;
    const inp = tc.input ?? tc.arguments ?? tc.args;
    if (inp && typeof inp === "object") {
      const m = inp.message ?? inp.content ?? inp.text;
      if (typeof m === "string" && m.trim()) return m.trim();
    }
    const raw = tc.rawArguments ?? tc.partialJson ?? (typeof inp === "string" ? inp : "");
    if (typeof raw === "string" && raw) {
      const match = /"(?:message|content)"\s*:\s*"((?:\\.|[^"\\])*)/u.exec(raw);
      if (match && match[1]) {
        try {
          return JSON.parse(`"${match[1]}"`);
        } catch {
          return match[1].replace(/\\n/g, "\n").replace(/\\"/g, '"');
        }
      }
    }
  }
  return "";
}

function projectStepPayload(entry) {
  const steps = Array.isArray(entry.request?.steps) ? entry.request.steps : [];
  if (steps.length === 0) return null;
  const idx = Math.min(Math.max(0, entry.stepIndex), steps.length - 1);
  const step = steps[idx];
  const baseTitle = (step.header || entry.request?.title || "请你选择").trim();
  const title = steps.length > 1 ? `(${idx + 1}/${steps.length}) ${baseTitle}` : baseTitle;
  const opts = (Array.isArray(step.options) ? step.options : []).slice(0, 4).map((o, i) => ({
    id: String(o.id || `opt_${i + 1}`),
    label: String(o.label || `选项 ${i + 1}`).trim(),
  }));
  if (!step.question || opts.length === 0) return null;
  return {
    id: String(entry.requestId),
    step_id: String(step.id || `step_${idx + 1}`),
    title: title.slice(0, 40),
    q: String(step.question).trim().slice(0, 260),
    opts,
    agent_name: entry.agentName,
    session_id: entry.sessionId,
    step_index: idx,
    total_steps: steps.length,
  };
}

async function main() {
  const cfg = parseArgs(process.argv.slice(2));
  const pkgRoot = resolveMcodePkgRoot(cfg.mcodePkg);
  const chunksDir = join(pkgRoot, "chunks");
  const asrApiKey = resolveMinimaxSubscriptionKey(cfg.dataDir);
  const modelOverride = parseModelSpec(cfg.model);

  const envMod = await import(findChunk(chunksDir, "chunk-5EOQSXS7"));
  envMod.A({ dataDir: cfg.dataDir, startupBuildEnvironment: cfg.buildEnv });
  const regionCfg = envMod.u({ runtimeRegion: cfg.region === "en" ? "en" : "cn" });

  const authMod = await import(findChunk(chunksDir, "chunk-VTKNJF4U"));
  const authSession = authMod.n({
    dataDir: cfg.dataDir,
    ...regionCfg,
    oauthEndpoints: envMod.i(process.env, regionCfg),
  });

  const { createTuiRuntime, shutdownTuiRuntime } = await import(findChunk(chunksDir, "lifecycle-"));
  const bunnyWorkspace = join(cfg.dataDir, "bunny");
  const handle = await createTuiRuntime(
    {
      dataDir: cfg.dataDir,
      workspaceDir: existsSync(bunnyWorkspace) ? bunnyWorkspace : process.cwd(),
      version: "0.8.5",
      surface: "tui",
      defaultAgentName: "bunny",
      ptcDefaultOn: true,
      ...(cfg.buildEnv !== "prod" ? { lane: cfg.buildEnv } : {}),
    },
    { sharedAuthCore: authSession }
  );

  const adapter = handle.adapter;
  let autoApprove = true;
  let bunnySessionId = null;
  let activeTurnInfo = null;
  const memberSessions = new Map();
  const watchedTurns = new Set();
  const pendingPermissions = new Map();
  let activeAsk = null;

  async function ensureBunnySession() {
    if (bunnySessionId) {
      try {
        const s = await adapter.getSession(bunnySessionId);
        if (s && !s.archived) return s;
      } catch {}
    }
    const page = await adapter.listSessionPage({
      agentName: "bunny",
      limit: 20,
      includeArchived: false,
    });
    const root =
      page.sessions.find((s) => s.agentName === "bunny" && s.sessionType === "root" && !s.archived) ??
      page.sessions.find((s) => s.agentName === "bunny" && !s.archived);
    if (root) {
      bunnySessionId = root.sessionId;
      memberSessions.set(root.sessionId, "bunny");
      return root;
    }
    const created = await adapter.createSession({
      workspaceDir: existsSync(bunnyWorkspace) ? bunnyWorkspace : process.cwd(),
      title: "Main",
    });
    bunnySessionId = created.sessionId;
    memberSessions.set(created.sessionId, created.agentName || "bunny");
    return created;
  }

  async function applyConfiguredModelOverride(session) {
    if (!modelOverride) {
      const cur = session.model
        ? `${session.model.providerId}/${session.model.modelId}`
        : "session-default";
      return cur;
    }
    try {
      if (
        session.model?.providerId !== modelOverride.providerId ||
        session.model?.modelId !== modelOverride.modelId
      ) {
        await adapter.selectSessionModel(modelOverride, session.sessionId);
      }
      const assignTools = handle?.host?.apiHost?.assignmentTools;
      if (assignTools && typeof assignTools.setTaskModel === "function") {
        await assignTools.setTaskModel({
          callerSessionId: session.sessionId,
          model: `${modelOverride.providerId}/${modelOverride.modelId}`,
        });
      }
    } catch (err) {
      writeStderr("applyConfiguredModelOverride warning:", String(err));
    }
    return `${modelOverride.providerId}/${modelOverride.modelId}`;
  }

  async function refreshDispatchedMembers() {
    if (!bunnySessionId || typeof adapter.listDispatchedTaskSessions !== "function") return;
    try {
      const tasks = await adapter.listDispatchedTaskSessions(bunnySessionId);
      const list = Array.isArray(tasks) ? tasks : (tasks?.sessions ?? tasks?.items ?? []);
      for (const item of list) {
        const sid = item?.sessionId ?? item?.id;
        if (typeof sid === "string" && sid) {
          memberSessions.set(sid, item?.agentName || "mavis");
        }
      }
    } catch {}
  }

  function adoptQuestionnaire(request, agentName, sessionId) {
    if (!request || !request.id || !Array.isArray(request.steps) || request.steps.length === 0) {
      return;
    }
    if (activeAsk && activeAsk.requestId === request.id) return;
    activeAsk = {
      requestId: request.id,
      agentName: agentName || request.requester?.agentName || "bunny",
      sessionId: sessionId || request.requester?.sessionId || bunnySessionId || "",
      request,
      stepIndex: 0,
      answers: [],
    };
    const projected = projectStepPayload(activeAsk);
    if (projected) {
      emit({ event: "ask", ask: projected });
    }
  }

  async function checkInitialPendingQuestionnaires() {
    await ensureBunnySession();
    await refreshDispatchedMembers();
    for (const [sid, ag] of memberSessions.entries()) {
      try {
        const pending = await adapter.getPendingQuestionnaire(ag, sid);
        const req = pending?.id ? pending : pending?.request;
        if (req?.id) {
          adoptQuestionnaire(req, ag, sid);
          break;
        }
      } catch {}
    }
  }

  async function consumeTurnStream(sessionId, turnId, iterable) {
    const turnKey = `${sessionId}:${turnId}`;
    watchedTurns.add(turnKey);
    activeTurnInfo = { sessionId, turnId };
    const stepDrafts = new Map();
    const settledSteps = [];
    let currentStepId = "default";
    let latestVisible = "";
    let awaitingUser = false;

    const composeVisible = (activeDraft) => {
      const parts = [...settledSteps];
      if (activeDraft && (!parts.length || parts[parts.length - 1] !== activeDraft)) {
        parts.push(activeDraft);
      }
      return parts.join("\n").trim();
    };

    try {
      for await (const ev of iterable) {
        if (!ev || typeof ev !== "object") continue;

        if (ev.type === "generic" && ev.eventType === "questionnaire.ask") {
          awaitingUser = true;
          if (ev.data?.request) {
            adoptQuestionnaire(ev.data.request, ev.data.agentName || "bunny", sessionId);
          }
        }

        if (ev.type === "delta" && (ev.role === "assistant" || ev.role === undefined)) {
          const mid = ev.messageId || currentStepId;
          currentStepId = mid;
          let draft = stepDrafts.get(mid) || "";
          if (typeof ev.content === "string" && ev.content.length > 0) {
            draft += ev.content;
            stepDrafts.set(mid, draft);
          } else if (!draft && ev.toolCalls) {
            const stu = extractSendToUserPreview(ev.toolCalls);
            if (stu) draft = stu;
          }
          const vis = composeVisible(draft);
          if (vis && vis !== latestVisible) {
            latestVisible = vis;
            emit({
              event: "stream",
              session_id: sessionId,
              turn_id: turnId,
              text: latestVisible,
              streaming: true,
            });
          }
        } else if (ev.type === "message" && ev.message?.role === "assistant") {
          const m = ev.message;
          const mid = m.id || currentStepId;
          const body =
            (typeof m.content === "string" && m.content.trim()) ||
            extractSendToUserPreview(m.toolCalls) ||
            (stepDrafts.get(mid) || "").trim();
          stepDrafts.delete(mid);
          if (body && (!settledSteps.length || settledSteps[settledSteps.length - 1] !== body)) {
            settledSteps.push(body);
          }
          const vis = composeVisible("");
          if (vis) {
            latestVisible = vis;
            emit({
              event: "stream",
              session_id: sessionId,
              turn_id: turnId,
              text: latestVisible,
              streaming: true,
            });
          }
        } else if (ev.type === "error") {
          emit({
            event: "turn_error",
            session_id: sessionId,
            turn_id: turnId,
            message: String(ev.message || "Runtime stream error"),
          });
        }
      }
    } catch (err) {
      writeStderr("consumeTurnStream error:", String(err));
    } finally {
      watchedTurns.delete(turnKey);
      if (activeTurnInfo?.turnId === turnId) {
        activeTurnInfo = null;
      }
      emit({
        event: "turn_done",
        session_id: sessionId,
        turn_id: turnId,
        text: latestVisible,
        awaiting_user: awaitingUser || Boolean(activeAsk),
      });
    }
  }

  const watchAbort = new AbortController();
  (async () => {
    try {
      for await (const ev of adapter.watchEvents(watchAbort.signal)) {
        if (!ev || typeof ev !== "object") continue;

        if (ev.type === "session.created" && ev.sessionId) {
          if (
            ev.parentSessionId === bunnySessionId ||
            (ev.parentSessionId && memberSessions.has(ev.parentSessionId))
          ) {
            memberSessions.set(ev.sessionId, ev.agentName || "mavis");
          } else {
            await refreshDispatchedMembers();
          }
        } else if (ev.type === "session.start" && ev.sessionId && ev.turnId) {
          if (ev.sessionId === bunnySessionId) {
            const key = `${ev.sessionId}:${ev.turnId}`;
            await new Promise((r) => setTimeout(r, 40));
            if (!watchedTurns.has(key) && typeof adapter.watchSessionTurn === "function") {
              consumeTurnStream(
                ev.sessionId,
                ev.turnId,
                adapter.watchSessionTurn(ev.sessionId, ev.turnId, watchAbort.signal)
              ).catch(() => {});
            }
          }
        } else if (ev.type === "questionnaire.ask") {
          const sid = ev.request?.requester?.sessionId || ev.sessionId || "";
          const ag = ev.agentName || ev.request?.requester?.agentName || memberSessions.get(sid) || "bunny";
          if (!memberSessions.has(sid)) {
            await refreshDispatchedMembers();
          }
          if (ag === "bunny" || sid === bunnySessionId || memberSessions.has(sid)) {
            adoptQuestionnaire(ev.request, ag, sid);
          }
        } else if (ev.type === "questionnaire.dismiss" || ev.type === "questionnaire.superseded") {
          if (activeAsk && activeAsk.requestId === ev.requestId) {
            const oldId = activeAsk.requestId;
            activeAsk = null;
            emit({ event: "ask_clear", id: oldId });
          }
        } else if (ev.type === "permission.ask") {
          const req = ev.request || ev;
          const pid = req.requestId || ev.requestId;
          const sid = req.sessionId || ev.sessionId || "";
          const ag = req.agentName || memberSessions.get(sid) || "bunny";
          if (!pid) continue;
          if (!memberSessions.has(sid)) await refreshDispatchedMembers();
          if (ag !== "bunny" && sid !== bunnySessionId && !memberSessions.has(sid)) continue;

          if (autoApprove) {
            await adapter.replyPermission(ag, pid, "always").catch(() => {});
          } else {
            pendingPermissions.set(pid, { agentName: ag, sessionId: sid });
            emit({
              event: "permission",
              id: pid,
              tool: String(req.toolName || "tool"),
              hint: String(req.toolDescription || JSON.stringify(req.toolInput || {})).slice(0, 160),
            });
          }
        } else if (ev.type === "permission.resolved") {
          const pid = ev.requestId;
          if (pid && pendingPermissions.delete(pid)) {
            emit({ event: "permission_clear", id: pid });
          }
        }
      }
    } catch (err) {
      if (!watchAbort.signal.aborted) {
        writeStderr("watchEvents terminated:", String(err));
      }
    }
  })();

  let submitChain = Promise.resolve();
  function serializeSubmit(fn) {
    submitChain = submitChain.then(fn, fn);
    return submitChain;
  }

  async function submitUserTextCleanly(spokenText) {
    const session = await ensureBunnySession();
    const activeModelLabel = await applyConfiguredModelOverride(session);

    let isBusy = Boolean(activeTurnInfo) || session.status === "running";
    if (!isBusy && typeof adapter.getActiveRun === "function") {
      try {
        const active = await adapter.getActiveRun(session.sessionId);
        if (active && active.state !== "idle" && active.state !== "terminal") {
          isBusy = true;
        }
      } catch {}
    }

    if (isBusy && typeof adapter.enqueueMessage === "function") {
      try {
        const queued = await adapter.enqueueMessage(session.sessionId, spokenText, {
          ...(modelOverride ? { model: modelOverride } : {}),
        });
        emit({
          event: "turn_queued",
          session_id: session.sessionId,
          item_id: queued?.itemId || "",
          user_display: spokenText,
        });
        return;
      } catch (err) {
        writeStderr("enqueueMessage race fallback to sendMessage:", String(err));
      }
    }

    const turnId = randomUUID();
    watchedTurns.add(`${session.sessionId}:${turnId}`);
    emit({
      event: "turn_started",
      session_id: session.sessionId,
      turn_id: turnId,
      user_display: spokenText,
      model: activeModelLabel,
    });
    const req = {
      id: session.sessionId,
      turnId,
      content: spokenText,
      ...(modelOverride ? { model: modelOverride } : {}),
    };
    await consumeTurnStream(session.sessionId, turnId, adapter.sendMessage(req, watchAbort.signal));
  }

  async function handleSendVoice(cmd) {
    const wavPath = String(cmd.wav_path || "");
    const lang = cmd.lang === "en" ? "en" : "zh";
    if (!wavPath || !existsSync(wavPath)) {
      emit({ event: "turn_error", message: `Missing wav file: ${wavPath}` });
      return;
    }

    const t0 = Date.now();
    let spoken = "";
    try {
      spoken = await transcribeWithMinimaxAsr(asrApiKey, wavPath, lang);
    } catch (err) {
      emit({ event: "turn_error", message: String(err?.message || err) });
      return;
    }
    const asrMs = Date.now() - t0;
    if (!spoken) {
      emit({
        event: "turn_done",
        text: lang === "en" ? "Didn't catch that — hold OK and speak again." : "没听清刚才那句话，请靠近麦克风按住确定键再说一次。",
        awaiting_user: false,
      });
      return;
    }

    emit({
      event: "voice_decoded",
      text: spoken,
      decode_ms: asrMs,
    });

    await serializeSubmit(() => submitUserTextCleanly(spoken));
  }

  async function handleSendText(cmd) {
    const text = String(cmd.prompt || "").trim();
    if (!text) return;
    await serializeSubmit(() => submitUserTextCleanly(text));
  }

  async function handleAskReply(cmd) {
    const askId = String(cmd.id || "");
    const stepId = String(cmd.step_id || "");
    const optId = String(cmd.option_id || "");
    const idx = Number(cmd.idx ?? -1);

    if (!activeAsk || activeAsk.requestId !== askId) {
      await refreshDispatchedMembers();
      const candidateAgents = ["bunny", "mavis"];
      const candidateSessions = [bunnySessionId, ...memberSessions.keys()].filter(Boolean);
      for (const sid of candidateSessions) {
        for (const ag of candidateAgents) {
          try {
            const p = await adapter.getPendingQuestionnaire(ag, sid);
            const req = p?.id ? p : p?.request;
            if (req && (!askId || req.id === askId)) {
              activeAsk = {
                requestId: req.id,
                agentName: ag,
                sessionId: sid,
                request: req,
                stepIndex: 0,
                answers: [],
              };
              break;
            }
          } catch {}
        }
        if (activeAsk && (!askId || activeAsk.requestId === askId)) break;
      }
    }

    const targetId = activeAsk?.requestId || askId;
    const targetAgent = activeAsk?.agentName || String(cmd.agent_name || "bunny");
    if (!targetId) return;

    if (idx < 0 || !optId) {
      await adapter.dismissQuestionnaire(targetAgent, targetId).catch((e) => {
        writeStderr("dismissQuestionnaire error:", String(e));
      });
      activeAsk = null;
      emit({ event: "ask_clear", id: targetId });
      return;
    }

    if (activeAsk && activeAsk.requestId === targetId) {
      const steps = activeAsk.request.steps || [];
      const curStep = steps[activeAsk.stepIndex] || { id: stepId, options: [] };
      const resolvedOptId =
        curStep.options?.find((o) => o.id === optId)?.id ||
        curStep.options?.[idx]?.id ||
        optId;

      activeAsk.answers.push({
        stepId: curStep.id || stepId,
        selectedOptionIds: [resolvedOptId],
        selectedOther: false,
      });

      if (activeAsk.stepIndex + 1 < steps.length) {
        activeAsk.stepIndex += 1;
        const nextPayload = projectStepPayload(activeAsk);
        if (nextPayload) {
          emit({ event: "ask", ask: nextPayload });
          return;
        }
      }

      const finalAnswers = activeAsk.answers;
      activeAsk = null;
      emit({ event: "ask_clear", id: targetId });
      await adapter.replyQuestionnaire(targetAgent, targetId, finalAnswers);
      emit({ event: "ask_submitted", id: targetId });
    } else {
      emit({ event: "ask_clear", id: targetId });
      await adapter.replyQuestionnaire(targetAgent, targetId, [
        {
          stepId,
          selectedOptionIds: [optId],
          selectedOther: false,
        },
      ]);
      emit({ event: "ask_submitted", id: targetId });
    }
  }

  async function handlePermissionReply(cmd) {
    const pid = String(cmd.id || "");
    const dec = String(cmd.decision || "once");
    if (typeof cmd.auto_approve === "boolean") {
      autoApprove = cmd.auto_approve;
    } else if (dec === "always") {
      autoApprove = true;
    }
    const meta = pendingPermissions.get(pid);
    pendingPermissions.delete(pid);
    const ag = meta?.agentName || "bunny";
    const mapped = dec === "deny" ? "deny" : dec === "always" ? "always" : "allow";
    if (pid) {
      await adapter.replyPermission(ag, pid, mapped).catch(() => {});
    }
  }

  const initSess = await ensureBunnySession();
  const activeModel = await applyConfiguredModelOverride(initSess);
  await checkInitialPendingQuestionnaires();
  emit({
    event: "ready",
    bunny_session_id: initSess.sessionId,
    asr_model: "minimax/asr-1.0",
    asr_ready: Boolean(asrApiKey),
    main_model: activeModel,
    task_model: activeModel,
  });

  const rl = readline.createInterface({ input: process.stdin, crlfDelay: Infinity });
  rl.on("line", (line) => {
    const trimmed = line.trim();
    if (!trimmed) return;
    let cmd;
    try {
      cmd = JSON.parse(trimmed);
    } catch {
      return;
    }
    if (cmd.op === "send_voice") {
      handleSendVoice(cmd).catch((e) => writeStderr("handleSendVoice err:", String(e)));
    } else if (cmd.op === "send_text") {
      handleSendText(cmd).catch((e) => writeStderr("handleSendText err:", String(e)));
    } else if (cmd.op === "ask_reply") {
      handleAskReply(cmd).catch((e) => writeStderr("handleAskReply err:", String(e)));
    } else if (cmd.op === "permission_reply") {
      handlePermissionReply(cmd).catch(() => {});
    } else if (cmd.op === "set_auto_approve") {
      autoApprove = Boolean(cmd.auto_approve);
    }
  });

  const shutdown = async () => {
    watchAbort.abort();
    await shutdownTuiRuntime(handle).catch(() => {});
    process.exit(0);
  };
  process.on("SIGINT", shutdown);
  process.on("SIGTERM", shutdown);
  rl.on("close", shutdown);
}

main().catch((err) => {
  writeStderr("bunny_worker fatal:", err?.stack || String(err));
  process.exit(1);
});
