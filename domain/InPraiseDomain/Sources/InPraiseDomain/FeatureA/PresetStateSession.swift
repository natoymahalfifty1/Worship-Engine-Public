import Foundation

/// Pure domain state machine for Feature A (Per-Scene Mod Wheel Save/Recall),
/// matching `LivePresetSession`, `PresetAutoSave.syncActiveModWheel`, and
/// `NoteDispatchKt.setModWheel(..., notify)` without audio/MIDI side effects.
public final class PresetStateSession {
    public private(set) var states: [PresetState]
    public private(set) var activeId: String?
    public var patchState: LivePatchState?
    public var autoSave: Bool
    public var keepCurrentModWheel: Bool
    public var options: PresetStateOptions
    public var barTiming: PresetStateBarTiming
    public var transitionDurationSec: Double
    public var transitionCurve: PresetStateTransitionCurve

    public private(set) var applyingState: Bool = false
    public private(set) var transitioning: Bool = false
    public private(set) var activeStateDirty: Bool = false
    public private(set) var currentModWheel: Int = 0
    public private(set) var transitionStartWheel: Int = 0
    public private(set) var transitionTarget: PresetState?
    public private(set) var transitionProgress: Double = 0.0

    /// Recorded pure domain notifications (mirrors `onModWheelMoved` + `queueModWheelMappings` when `notify == true`).
    public private(set) var modWheelNotificationCount: Int = 0
    public private(set) var synchronousToneFilterPushCount: Int = 0
    public private(set) var overwriteCount: Int = 0

    public init(
        states: [PresetState] = [],
        activeId: String? = nil,
        patchState: LivePatchState? = nil,
        autoSave: Bool = false,
        keepCurrentModWheel: Bool = false,
        options: PresetStateOptions = PresetStateOptions(),
        barTiming: PresetStateBarTiming = PresetStateBarTiming(),
        transitionDurationSec: Double = 0.4,
        transitionCurve: PresetStateTransitionCurve = .easeInOut
    ) {
        self.states = states
        self.activeId = activeId
        self.patchState = patchState
        self.autoSave = autoSave
        self.keepCurrentModWheel = keepCurrentModWheel
        self.options = options
        self.barTiming = barTiming
        self.transitionDurationSec = transitionDurationSec
        self.transitionCurve = transitionCurve
    }

    public func addOrReplaceState(_ state: PresetState) {
        if let idx = states.firstIndex(where: { $0.id == state.id }) {
            states[idx] = state
        } else {
            states.append(state)
        }
    }

    /// Mirrors `NoteDispatchKt.setModWheel(..., p3 = notify)`.
    /// - `notify == true`: user/CC1 input; updates `currentModWheel`, increments notification count,
    ///   pushes tone filter, and triggers `saveActiveModWheel` regardless of `autoSave`.
    /// - `notify == false`: scene recall/transition; updates `currentModWheel` and pushes tone filter
    ///   without triggering `onModWheelMoved` or `saveActiveModWheel`.
    public func setModWheel(_ value: Int, notify: Bool) {
        let clamped = ModWheelUtilities.clamp(value)
        currentModWheel = clamped
        patchState?.modWheel = clamped
        synchronousToneFilterPushCount += 1

        if notify {
            modWheelNotificationCount += 1
            saveActiveModWheel(clamped)
        }
    }

    /// Mirrors `LivePresetSession.saveActiveModWheel(I)V`.
    /// Intentionally independent of `autoSave` so active-scene Mod Wheel updates persist across scene switches.
    public func saveActiveModWheel(_ value: Int) {
        guard !applyingState, !keepCurrentModWheel, !transitioning, let activeId else {
            return
        }
        let clamped = ModWheelUtilities.clamp(value)
        guard let idx = states.firstIndex(where: { $0.id == activeId }) else {
            return
        }
        if let existing = states[idx].snapshot.modWheel, existing == clamped {
            return
        }
        states[idx].snapshot.modWheel = clamped
    }

    public func markActiveStateDirty() {
        guard !applyingState else {
            return
        }
        activeStateDirty = true
    }

    public func overwriteActive() {
        guard let activeId, let idx = states.firstIndex(where: { $0.id == activeId }) else {
            return
        }
        if !keepCurrentModWheel {
            states[idx].snapshot.modWheel = currentModWheel
        }
        activeStateDirty = false
        overwriteCount += 1
    }

    /// Mirrors `LivePresetSession.select`: auto-saves dirty active state only when `autoSave == true && !transitioning`,
    /// and resolves the latest `PresetState` from `states` by `id`.
    public func select(state: PresetState, animated: Bool = false) {
        if state.id == activeId && !transitioning {
            return
        }
        if autoSave && !transitioning && activeStateDirty {
            overwriteActive()
        }
        let resolved = states.first(where: { $0.id == state.id }) ?? state
        if animated && transitionDurationSec > 0.0 {
            startTransition(to: resolved)
        } else {
            apply(state: resolved)
        }
    }

    /// Mirrors `LivePresetSession.apply`.
    public func apply(state: PresetState) {
        cancelTransition()
        applyingState = true
        defer { applyingState = false }

        let targetWheel: Int
        if !keepCurrentModWheel {
            let clamped = ModWheelUtilities.clamp(state.snapshot.modWheel ?? 0)
            setModWheel(clamped, notify: false)
            targetWheel = clamped
        } else {
            targetWheel = currentModWheel
        }

        if var livePatch = patchState {
            PresetStateRecall.applyToPatch(
                state.snapshot,
                patch: &livePatch,
                modWheel: targetWheel,
                options: options,
                modWheelControlApplier: ModWheelControls.defaultApplier
            )
            patchState = livePatch
        }

        activeId = state.id
        activeStateDirty = false
    }

    public func startTransition(to state: PresetState) {
        cancelTransition()
        transitioning = true
        transitionTarget = state
        transitionStartWheel = currentModWheel
        transitionProgress = 0.0
    }

    /// Advances an active transition to normalized `rawProgress` (`0.0...1.0`) using `transitionCurve`.
    public func stepTransition(rawProgress: Double) {
        guard transitioning, let target = transitionTarget else {
            return
        }
        let clampedProgress = min(max(rawProgress, 0.0), 1.0)
        transitionProgress = clampedProgress
        let curved = transitionCurve.value(at: clampedProgress)

        applyingState = true
        if !keepCurrentModWheel {
            let endWheel = ModWheelUtilities.clamp(target.snapshot.modWheel ?? 0)
            let interpolated = Double(transitionStartWheel) + (Double(endWheel) - Double(transitionStartWheel)) * curved
            let rounded = ModWheelUtilities.clamp(Int(interpolated.rounded()))
            if rounded != currentModWheel || clampedProgress >= 1.0 {
                setModWheel(rounded, notify: false)
            }
        }
        applyingState = false

        if clampedProgress >= 1.0 {
            if var livePatch = patchState {
                applyingState = true
                let targetWheel: Int = keepCurrentModWheel
                    ? currentModWheel
                    : ModWheelUtilities.clamp(target.snapshot.modWheel ?? 0)
                PresetStateRecall.applyToPatch(
                    target.snapshot,
                    patch: &livePatch,
                    modWheel: targetWheel,
                    options: options,
                    modWheelControlApplier: ModWheelControls.defaultApplier
                )
                patchState = livePatch
                applyingState = false
            }
            activeId = target.id
            activeStateDirty = false
            transitioning = false
            transitionTarget = nil
        }
    }

    public func cancelTransition() {
        transitioning = false
        transitionTarget = nil
        transitionProgress = 0.0
    }

    // Test-only seam for verifying `applyingState` guard.
    public func withApplyingStateGuardForTesting(_ body: () -> Void) {
        applyingState = true
        defer { applyingState = false }
        body()
    }
}
