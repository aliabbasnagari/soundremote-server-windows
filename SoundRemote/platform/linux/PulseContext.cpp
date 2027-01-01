#include "PulseContext.h"

#include <utility>

#include "portable/AudioError.h"

PulseContext::PulseContext(const std::string& applicationName) {
	mainloop_ = pa_threaded_mainloop_new();
	if (!mainloop_) {
		throw Audio::Error("Couldn't create a PulseAudio main loop.");
	}
	context_ = pa_context_new(pa_threaded_mainloop_get_api(mainloop_), applicationName.c_str());
	if (!context_) {
		close();
		throw Audio::Error("Couldn't create a PulseAudio context.");
	}
	pa_context_set_state_callback(context_, [](pa_context* context, void* userData) {
		auto* self = static_cast<PulseContext*>(userData);
		self->signal();
		if (!PA_CONTEXT_IS_GOOD(pa_context_get_state(context)) && self->disconnectCallback_) {
			self->disconnectCallback_();
		}
	}, this);

	std::string error;
	if (pa_threaded_mainloop_start(mainloop_) < 0) {
		error = "couldn't start the PulseAudio thread";
	} else {
		const Lock lock(*this);
		if (pa_context_connect(context_, nullptr, PA_CONTEXT_NOFLAGS, nullptr) < 0) {
			error = lastError();
		} else {
			auto state = pa_context_get_state(context_);
			while (PA_CONTEXT_IS_GOOD(state) && state != PA_CONTEXT_READY) {
				wait();
				state = pa_context_get_state(context_);
			}
			if (state != PA_CONTEXT_READY) {
				error = lastError();
			}
		}
	}
	if (!error.empty()) {
		close();
		throw Audio::Error("Couldn't connect to the sound server (PulseAudio or PipeWire): "
			+ error + ".");
	}
}

PulseContext::~PulseContext() {
	close();
}

void PulseContext::setDisconnectCallback(std::function<void()> callback) {
	const Lock lock(*this);
	disconnectCallback_ = std::move(callback);
}

bool PulseContext::finish(pa_operation* operation) const {
	if (!operation) { return false; }
	// Operations are cancelled if the connection is lost, so this can't wait forever.
	while (pa_operation_get_state(operation) == PA_OPERATION_RUNNING) {
		wait();
	}
	const bool done = pa_operation_get_state(operation) == PA_OPERATION_DONE;
	pa_operation_unref(operation);
	return done;
}

std::string PulseContext::lastError() const {
	return pa_strerror(pa_context_errno(context_));
}

void PulseContext::close() {
	if (context_) {
		const Lock lock(*this);
		pa_context_set_state_callback(context_, nullptr, nullptr);
		pa_context_set_subscribe_callback(context_, nullptr, nullptr);
		pa_context_disconnect(context_);
		pa_context_unref(context_);
		context_ = nullptr;
	}
	if (mainloop_) {
		pa_threaded_mainloop_stop(mainloop_);
		pa_threaded_mainloop_free(mainloop_);
		mainloop_ = nullptr;
	}
}
