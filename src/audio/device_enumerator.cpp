// audio device enumeration via PulseAudio (PipeWire pulse-compat on Mint)
//
// Output devices are PulseAudio sinks; loopback capture records the sink's
// monitor source ("<sink>.monitor"). Input devices are sources that are not
// monitors.

#include "device_enumerator.h"

#include <cstdio>
#include <cstring>

#include <pulse/pulseaudio.h>

namespace pm
{

	namespace
	{
		struct enum_state {
			pa_threaded_mainloop* mainloop = nullptr;
			std::vector< audio_device_info > inputs;
			std::vector< audio_device_info > outputs;
			std::string default_sink;
			std::string default_source;
		};

		bool ends_with( const std::string& s, const char* suffix )
		{
			size_t n = std::strlen( suffix );
			return s.size( ) >= n && s.compare( s.size( ) - n, n, suffix ) == 0;
		}

		void server_info_cb( pa_context*, const pa_server_info* info, void* userdata )
		{
			auto* st = static_cast< enum_state* >( userdata );
			if ( info ) {
				if ( info->default_sink_name )
					st->default_sink = info->default_sink_name;
				if ( info->default_source_name )
					st->default_source = info->default_source_name;
			}
			pa_threaded_mainloop_signal( st->mainloop, 0 );
		}

		void sink_info_cb( pa_context*, const pa_sink_info* info, int eol, void* userdata )
		{
			auto* st = static_cast< enum_state* >( userdata );
			if ( eol > 0 ) {
				pa_threaded_mainloop_signal( st->mainloop, 0 );
				return;
			}
			if ( !info || !info->name )
				return;
			audio_device_info dev;
			dev.id         = info->name;
			dev.name       = info->description ? info->description : info->name;
			dev.type       = device_type::output;
			dev.is_default = false;
			st->outputs.push_back( std::move( dev ) );
		}

		void source_info_cb( pa_context*, const pa_source_info* info, int eol, void* userdata )
		{
			auto* st = static_cast< enum_state* >( userdata );
			if ( eol > 0 ) {
				pa_threaded_mainloop_signal( st->mainloop, 0 );
				return;
			}
			if ( !info || !info->name )
				return;
			// Monitors belong to the loopback path, not the input list.
			if ( info->monitor_of_sink != PA_INVALID_INDEX || ends_with( info->name, ".monitor" ) )
				return;
			audio_device_info dev;
			dev.id         = info->name;
			dev.name       = info->description ? info->description : info->name;
			dev.type       = device_type::input;
			dev.is_default = false;
			st->inputs.push_back( std::move( dev ) );
		}

		void context_state_cb( pa_context* ctx, void* userdata )
		{
			auto* st = static_cast< enum_state* >( userdata );
			pa_context_state_t state = pa_context_get_state( ctx );
			if ( state == PA_CONTEXT_READY || state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED )
				pa_threaded_mainloop_signal( st->mainloop, 0 );
		}

		bool run_op( pa_threaded_mainloop* ml, pa_operation* op )
		{
			if ( !op )
				return false;
			while ( pa_operation_get_state( op ) == PA_OPERATION_RUNNING )
				pa_threaded_mainloop_wait( ml );
			bool ok = pa_operation_get_state( op ) == PA_OPERATION_DONE;
			pa_operation_unref( op );
			return ok;
		}
	} // namespace

	struct device_enumerator::impl {
		std::vector< audio_device_info > input_devices;
		std::vector< audio_device_info > output_devices;
		audio_device_info default_input;
		audio_device_info default_output;
		bool available = false;
	};

	device_enumerator::device_enumerator( ) : impl_( std::make_unique< impl >( ) ) { }

	device_enumerator::~device_enumerator( )
	{
		shutdown( );
	}

	bool device_enumerator::initialize( )
	{
		refresh( );
		return impl_->available;
	}

	void device_enumerator::shutdown( )
	{
		impl_->input_devices.clear( );
		impl_->output_devices.clear( );
		impl_->available = false;
	}

	std::vector< audio_device_info > device_enumerator::get_input_devices( ) const
	{
		return impl_->input_devices;
	}

	std::vector< audio_device_info > device_enumerator::get_output_devices( ) const
	{
		return impl_->output_devices;
	}

	std::vector< audio_device_info > device_enumerator::get_all_devices( ) const
	{
		std::vector< audio_device_info > all;
		all.reserve( impl_->input_devices.size( ) + impl_->output_devices.size( ) );
		all.insert( all.end( ), impl_->input_devices.begin( ), impl_->input_devices.end( ) );
		all.insert( all.end( ), impl_->output_devices.begin( ), impl_->output_devices.end( ) );
		return all;
	}

	audio_device_info device_enumerator::get_default_input_device( ) const
	{
		return impl_->default_input;
	}

	audio_device_info device_enumerator::get_default_output_device( ) const
	{
		return impl_->default_output;
	}

	void device_enumerator::refresh( )
	{
		impl_->input_devices.clear( );
		impl_->output_devices.clear( );
		impl_->available = false;

		enum_state st;
		st.mainloop = pa_threaded_mainloop_new( );
		if ( !st.mainloop ) {
			fprintf( stderr, "playback-meters: could not create PulseAudio mainloop\n" );
			return;
		}
		pa_mainloop_api* api = pa_threaded_mainloop_get_api( st.mainloop );
		pa_context* ctx      = pa_context_new( api, "playback-meters" );
		if ( !ctx || pa_threaded_mainloop_start( st.mainloop ) < 0 ) {
			fprintf( stderr, "playback-meters: could not start PulseAudio mainloop\n" );
			if ( ctx )
				pa_context_unref( ctx );
			pa_threaded_mainloop_free( st.mainloop );
			return;
		}

		pa_threaded_mainloop_lock( st.mainloop );
		pa_context_set_state_callback( ctx, context_state_cb, &st );
		if ( pa_context_connect( ctx, nullptr, PA_CONTEXT_NOFLAGS, nullptr ) < 0 ) {
			fprintf( stderr, "playback-meters: no PulseAudio/PipeWire server reachable (%s). Audio capture disabled; meters will stay idle.\n",
			         pa_strerror( pa_context_errno( ctx ) ) );
		} else {
			while ( true ) {
				pa_context_state_t state = pa_context_get_state( ctx );
				if ( state == PA_CONTEXT_READY )
					break;
				if ( state == PA_CONTEXT_FAILED || state == PA_CONTEXT_TERMINATED ) {
					fprintf( stderr,
					         "playback-meters: no PulseAudio/PipeWire server reachable (%s). "
					         "Audio capture disabled; meters will stay idle.\n",
					         pa_strerror( pa_context_errno( ctx ) ) );
					break;
				}
				pa_threaded_mainloop_wait( st.mainloop );
			}

			if ( pa_context_get_state( ctx ) == PA_CONTEXT_READY ) {
				run_op( st.mainloop, pa_context_get_server_info( ctx, server_info_cb, &st ) );
				run_op( st.mainloop, pa_context_get_sink_info_list( ctx, sink_info_cb, &st ) );
				run_op( st.mainloop, pa_context_get_source_info_list( ctx, source_info_cb, &st ) );
				impl_->available = true;
			}
		}
		pa_context_disconnect( ctx );
		pa_context_unref( ctx );
		pa_threaded_mainloop_unlock( st.mainloop );
		pa_threaded_mainloop_stop( st.mainloop );
		pa_threaded_mainloop_free( st.mainloop );

		if ( !impl_->available )
			return;

		impl_->input_devices  = std::move( st.inputs );
		impl_->output_devices = std::move( st.outputs );

		for ( auto& dev : impl_->output_devices ) {
			dev.is_default = ( dev.id == st.default_sink );
			if ( dev.is_default )
				impl_->default_output = dev;
		}
		for ( auto& dev : impl_->input_devices ) {
			dev.is_default = ( dev.id == st.default_source );
			if ( dev.is_default )
				impl_->default_input = dev;
		}
	}

} // namespace pm
