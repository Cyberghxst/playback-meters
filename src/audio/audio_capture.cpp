// PulseAudio capture implementation (PipeWire pulse-compat on Mint)
//
// Loopback ("what you hear") records the monitor source of a sink:
//   device_id = sink name  ->  record "<sink>.monitor"
//   device_id = ""         ->  record monitor of the default sink
// Input capture records the named source directly ("" = default source).
//
// Format is fixed float32 stereo at 48 kHz; PulseAudio/PipeWire resamples
// and remixes to it, so the meters always see the layout they expect.

#include "audio_capture.h"

#include <cstdio>
#include <cstring>

#include <pulse/pulseaudio.h>

namespace pm
{

	// ring buffer for captured samples (10 seconds at 48kHz stereo)
	static constexpr size_t k_ring_buffer_size = 48000 * 2 * 10;

	struct audio_capture::impl {
		pa_threaded_mainloop* mainloop = nullptr;
		pa_context* context            = nullptr;
		pa_stream* stream              = nullptr;
		ring_buffer< sample_t, k_ring_buffer_size > buffer;
		bool is_loopback = false;
		// set from callbacks (mainloop thread), read by start()
		bool context_ready  = false;
		bool context_failed = false;
		bool stream_ready   = false;
		bool stream_failed  = false;
		audio_capture* owner = nullptr;
	};

	namespace
	{
		void context_state_cb( pa_context* ctx, void* userdata )
		{
			auto* impl = static_cast< audio_capture::impl* >( userdata );
			pa_context_state_t state = pa_context_get_state( ctx );
			if ( state == PA_CONTEXT_READY ) {
				impl->context_ready = true;
				pa_threaded_mainloop_signal( impl->mainloop, 0 );
			} else if ( state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED ) {
				impl->context_failed = true;
				pa_threaded_mainloop_signal( impl->mainloop, 0 );
			}
		}

		void stream_state_cb( pa_stream* stream, void* userdata )
		{
			auto* impl = static_cast< audio_capture::impl* >( userdata );
			pa_stream_state_t state = pa_stream_get_state( stream );
			if ( state == PA_STREAM_READY ) {
				impl->stream_ready = true;
				pa_threaded_mainloop_signal( impl->mainloop, 0 );
			} else if ( state == PA_STREAM_FAILED || state == PA_STREAM_TERMINATED ) {
				impl->stream_failed = true;
				pa_threaded_mainloop_signal( impl->mainloop, 0 );
			}
		}

		void stream_read_cb( pa_stream* stream, size_t, void* userdata )
		{
			auto* impl = static_cast< audio_capture::impl* >( userdata );
			while ( pa_stream_readable_size( stream ) > 0 ) {
				const void* data = nullptr;
				size_t bytes     = 0;
				if ( pa_stream_peek( stream, &data, &bytes ) < 0 )
					break;
				if ( bytes > 0 && data ) {
					const sample_t* samples = static_cast< const sample_t* >( data );
					size_t sample_count     = bytes / sizeof( sample_t );
					impl->buffer.push( samples, sample_count );
					if ( impl->owner )
						impl->owner->dispatch_samples( samples, sample_count / 2, 2 );
				}
				pa_stream_drop( stream );
			}
		}
	} // namespace

	audio_capture::audio_capture( ) : impl_( std::make_unique< impl >( ) )
	{
		impl_->owner = this;
	}

	audio_capture::~audio_capture( )
	{
		stop( );
	}

	bool audio_capture::start( const std::string& device_id, bool is_loopback )
	{
		if ( capturing_ )
			stop( );

		impl_->is_loopback    = is_loopback;
		impl_->context_ready  = false;
		impl_->context_failed = false;
		impl_->stream_ready   = false;
		impl_->stream_failed  = false;
		sample_rate_          = k_default_sample_rate;
		channels_             = k_default_channels;

		// Resolve the PulseAudio source to record.
		std::string source;
		if ( is_loopback ) {
			// Empty id: "@DEFAULT_MONITOR@" is understood by PulseAudio and
			// PipeWire's pulse server as the default sink's monitor.
			source = device_id.empty( ) ? "@DEFAULT_MONITOR@" : device_id + ".monitor";
		} else {
			source = device_id; // empty = default source
		}

		impl_->mainloop = pa_threaded_mainloop_new( );
		if ( !impl_->mainloop )
			return false;
		pa_mainloop_api* api = pa_threaded_mainloop_get_api( impl_->mainloop );
		impl_->context       = pa_context_new( api, "playback-meters" );
		if ( !impl_->context || pa_threaded_mainloop_start( impl_->mainloop ) < 0 ) {
			stop( );
			return false;
		}

		pa_threaded_mainloop_lock( impl_->mainloop );
		pa_context_set_state_callback( impl_->context, context_state_cb, impl_.get( ) );
		bool ok = pa_context_connect( impl_->context, nullptr, PA_CONTEXT_NOFLAGS, nullptr ) >= 0;
		while ( ok && !impl_->context_ready && !impl_->context_failed )
			pa_threaded_mainloop_wait( impl_->mainloop );
		ok = ok && impl_->context_ready;
		if ( !ok ) {
			fprintf( stderr, "playback-meters: PulseAudio connect failed: %s\n",
			         pa_strerror( pa_context_errno( impl_->context ) ) );
			pa_threaded_mainloop_unlock( impl_->mainloop );
			stop( );
			return false;
		}

		pa_sample_spec spec;
		spec.format   = PA_SAMPLE_FLOAT32LE;
		spec.rate     = static_cast< uint32_t >( sample_rate_ );
		spec.channels = static_cast< uint8_t >( channels_ );

		impl_->stream = pa_stream_new( impl_->context, "playback-meters capture", &spec, nullptr );
		if ( !impl_->stream ) {
			pa_threaded_mainloop_unlock( impl_->mainloop );
			stop( );
			return false;
		}
		pa_stream_set_state_callback( impl_->stream, stream_state_cb, impl_.get( ) );
		pa_stream_set_read_callback( impl_->stream, stream_read_cb, impl_.get( ) );

		pa_buffer_attr attr;
		attr.maxlength = static_cast< uint32_t >( -1 );
		attr.tlength   = static_cast< uint32_t >( -1 );
		attr.prebuf    = static_cast< uint32_t >( -1 );
		attr.minreq    = static_cast< uint32_t >( -1 );
		// ~10 ms fragments keep the meters responsive
		attr.fragsize = static_cast< uint32_t >( sample_rate_ / 100 * channels_ * sizeof( sample_t ) );

		ok = pa_stream_connect_record( impl_->stream, source.empty( ) ? nullptr : source.c_str( ), &attr,
		                               PA_STREAM_ADJUST_LATENCY ) >= 0;
		while ( ok && !impl_->stream_ready && !impl_->stream_failed )
			pa_threaded_mainloop_wait( impl_->mainloop );
		ok = ok && impl_->stream_ready;
		if ( !ok ) {
			fprintf( stderr, "playback-meters: could not record from '%s': %s\n",
			         source.empty( ) ? "(default source)" : source.c_str( ),
			         pa_strerror( pa_context_errno( impl_->context ) ) );
			pa_threaded_mainloop_unlock( impl_->mainloop );
			stop( );
			return false;
		}
		pa_threaded_mainloop_unlock( impl_->mainloop );

		capturing_ = true;
		return true;
	}

	void audio_capture::stop( )
	{
		capturing_ = false;

		if ( impl_->mainloop ) {
			pa_threaded_mainloop_lock( impl_->mainloop );
			if ( impl_->stream ) {
				pa_stream_set_read_callback( impl_->stream, nullptr, nullptr );
				pa_stream_set_state_callback( impl_->stream, nullptr, nullptr );
				pa_stream_disconnect( impl_->stream );
				pa_stream_unref( impl_->stream );
				impl_->stream = nullptr;
			}
			if ( impl_->context ) {
				pa_context_set_state_callback( impl_->context, nullptr, nullptr );
				pa_context_disconnect( impl_->context );
				pa_context_unref( impl_->context );
				impl_->context = nullptr;
			}
			pa_threaded_mainloop_unlock( impl_->mainloop );
			pa_threaded_mainloop_stop( impl_->mainloop );
			pa_threaded_mainloop_free( impl_->mainloop );
			impl_->mainloop = nullptr;
		}
	}

	void audio_capture::capture_loop( )
	{
		// PulseAudio delivers samples on its own mainloop thread; the read
		// callback above replaces the WASAPI polling loop.
	}

	size_t audio_capture::get_samples( sample_t* dest, size_t max_samples )
	{
		return impl_->buffer.pop( dest, max_samples );
	}

	size_t audio_capture::samples_available( ) const
	{
		return impl_->buffer.available( );
	}

} // namespace pm
