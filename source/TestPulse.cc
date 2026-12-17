// Test pulse generator + monitor for the ADALM2000.
// Analog Out channel 1 (W1) outputs a unipolar square wave (0 V -> amplitude, 50% duty),
// which is fed into the detector readout chain; Analog In is read out exactly like RD-daq
// and saved in the same text format, so run_rd_ana.py can analyze the result.
#include <cmath>
#include <csignal>
#include <exception>
#include <iostream>
#include <libm2k/analog/m2kanalogin.hpp>
#include <libm2k/analog/m2kanalogout.hpp>
#include <libm2k/contextbuilder.hpp>
#include <libm2k/m2k.hpp>
#include <sstream>
#include <stdio.h>
#include <string.h>
#include <sys/time.h>
#include <vector>

using namespace std;
using namespace libm2k;
using namespace libm2k::analog;
using namespace libm2k::context;

const double AOUT_MAX_VOLTAGE     = 5.0;     // V, ADALM2000 analog output range is +/-5 V
const int    AOUT_MAX_BUFFER_SIZE = 100000;  // samples per period kept in the cyclic DAC buffer

volatile sig_atomic_t stop_requested = 0;

void HandleSigint( int )
{
    stop_requested = 1;
}

// Pick the DAC sample rate whose integer samples-per-period gives the frequency closest to
// the requested one (higher rate preferred on ties, for sharper edges).
bool ChooseDacSetting( const vector<double> &rates, double freq, double &best_rate, int &best_n )
{
    double best_err = -1.0;
    for ( double rate : rates ) {
        const int n = static_cast<int>( std::lround( rate / freq ) );
        if ( n < 2 || n > AOUT_MAX_BUFFER_SIZE )
            continue;
        const double err = fabs( rate / n - freq ) / freq;
        if ( best_err < 0 || err < best_err - 1e-12 || ( fabs( err - best_err ) <= 1e-12 && rate > best_rate ) ) {
            best_err  = err;
            best_rate = rate;
            best_n    = n;
        }
    }
    return best_err >= 0;
}

int main( int argc, char *argv[] )
{
    struct timeval tv;

    if ( argc != 12 ) {
        printf( "./RD-testpulse outfileheader n_events sub_entries sampling_rate(Hz) sampling_number dynamic_range_(0(+/-25V) or 1(+/-2.5V)) ch1_Vth(V) Trig_Edge_(RISE=0 or FALL=1) pulse_freq(Hz) pulse_amplitude(V) comment\n" );
        printf( "ex) RD-testpulse 20261217/RD 1000 1000 10000000 1024 1 0.1 0 100 1.0 comment\n" );
        return -1;
    }

    //----------------------------
    //  configure
    const char *fheader       = argv[1];
    long        n_events      = atol( argv[2] );
    int         sub_entries   = atoi( argv[3] );
    double      sampling_rate = double( atof( argv[4] ) );  // Hz
    double      sampling_num  = atoi( argv[5] );
    int         dynamic_range = atoi( argv[6] );
    double      Vth1          = double( atof( argv[7] ) );  // V (TRIGGER THRESHOLD)
    int         trig_edge     = atoi( argv[8] );
    double      pulse_freq    = double( atof( argv[9] ) );   // Hz
    double      pulse_amp     = double( atof( argv[10] ) );  // V
    const char *comment       = argv[11];
    //----------------------------

    if ( n_events <= 0 || sub_entries <= 0 ) {
        printf( "n_events and sub_entries must be positive.\n" );
        return -1;
    }
    if ( pulse_freq <= 0 ) {
        printf( "pulse_freq must be positive.\n" );
        return -1;
    }
    if ( pulse_amp <= 0 || pulse_amp > AOUT_MAX_VOLTAGE ) {
        printf( "pulse_amplitude must be in (0, %.1f] V.\n", AOUT_MAX_VOLTAGE );
        return -1;
    }

    M2k *ctx = m2kOpen( );
    if ( !ctx ) {
        std::cout << "Connection Error: No ADALM2000 device available/connected to your PC." << std::endl;
        return 1;
    }

    ctx->calibrateADC( );
    ctx->calibrateDAC( );
    // Bound each blocking read so Ctrl+C is noticed even while no trigger arrives.
    ctx->setTimeout( 1000 );  // ms

    M2kAnalogIn  *ain  = ctx->getAnalogIn( );
    M2kAnalogOut *aout = ctx->getAnalogOut( );
    ain->setVerticalOffset( ANALOG_IN_CHANNEL_1, 0 );
    ain->setVerticalOffset( ANALOG_IN_CHANNEL_2, 0 );
    M2kHardwareTrigger *trig = ain->getTrigger( );

    // Setup analog in (same as RD-daq)
    ain->enableChannel( 0, true );
    ain->enableChannel( 1, true );
    ain->setSampleRate( sampling_rate );
    ain->setRange( (ANALOG_IN_CHANNEL)0, (M2K_RANGE)dynamic_range );
    ain->setRange( (ANALOG_IN_CHANNEL)1, (M2K_RANGE)dynamic_range );

    trig->setAnalogSource( CHANNEL_1 );
    trig->setAnalogDelay( -int( sampling_num / 2 ) );
    trig->setAnalogCondition( 0, (M2K_TRIGGER_CONDITION_ANALOG)trig_edge );
    trig->setAnalogLevel( 0, Vth1 );
    trig->setAnalogMode( 0, ANALOG );

    // Setup analog out: unipolar square wave, 50% duty
    double dac_rate          = 0.0;
    int    samples_per_cycle = 0;
    if ( !ChooseDacSetting( aout->getAvailableSampleRates( 0 ), pulse_freq, dac_rate, samples_per_cycle ) ) {
        printf( "Cannot generate %.3f Hz with the available DAC sample rates.\n", pulse_freq );
        contextClose( ctx );
        return 1;
    }
    const double   actual_freq = dac_rate / samples_per_cycle;
    vector<double> waveform( samples_per_cycle, 0.0 );
    for ( int i = 0; i < samples_per_cycle / 2; i++ ) {
        waveform[i] = pulse_amp;
    }
    aout->enableChannel( 0, true );
    aout->setSampleRate( 0, dac_rate );
    aout->setCyclic( 0, true );

    string strfheader = fheader;
    string fname      = strfheader;
    string fconfname  = strfheader + ".cnf";
    string fratefname = strfheader + "_rate.dat";

    printf( "-------- SETTING CONFIGURE --------\n" );
    printf( "RUN CONFIG FILE NAME   : %s\n", fconfname.c_str( ) );
    printf( "OUTPUT FILE NAME       : %s\n", fname.c_str( ) );
    printf( "NUMBER OF EVENTS       : %ld\n", n_events );
    printf( "SAMPLING RATE          : %.1lf (Hz)\n", sampling_rate );
    printf( "SAMPLING NUMBER        : %.0lf\n", sampling_num );
    printf( "DYNAMIC RANGE          : %d (0=+/-25V,1=+/-2.5V)\n", dynamic_range );
    printf( "TRIGGER THRESHOLD CH1  : %.3lf (V)\n", Vth1 );
    printf( "TRIGGER EDGE (R=0,F=1) : %d\n", trig_edge );
    printf( "TEST PULSE FREQUENCY   : %.3lf (Hz) (requested %.3lf Hz)\n", actual_freq, pulse_freq );
    printf( "TEST PULSE AMPLITUDE   : %.3lf (V) (square, 0 V low, 50%% duty)\n", pulse_amp );
    printf( "TEST PULSE DAC RATE    : %.0lf (Hz), %d samples/cycle\n", dac_rate, samples_per_cycle );
    printf( "-----------------------------------\n" );

    FILE *fconf  = fopen( fconfname.c_str( ), "w" );
    FILE *fratef = fopen( fratefname.c_str( ), "w" );
    if ( fconf == NULL || fratef == NULL ) {
        printf( "cannot open config/rate file.\n" );
        contextClose( ctx );
        return -1;
    }
    // Keep the same keys/format as RD-daq: run_rd_ana.py parses these lines.
    fprintf( fconf, "---------- RUN CONFIGURE ----------\n" );
    fprintf( fconf, "RUN CONFIG FILE NAME   : %s\n", fconfname.c_str( ) );
    fprintf( fconf, "OUTPUT FILE NAME       : %s\n", fname.c_str( ) );
    fprintf( fconf, "SAMPLING RATE          : %.1lf (Hz)\n", sampling_rate );
    fprintf( fconf, "SAMPLING NUMBER        : %.0lf\n", sampling_num );
    fprintf( fconf, "DYNAMIC RANGE          : %d (0=+/-25V,1=+/-2.5V)\n", dynamic_range );
    fprintf( fconf, "TRIGGER THRESHOLD CH1  : %.3lf (V)\n", Vth1 );
    fprintf( fconf, "TRIGGER THRESHOLD CH2  : %.3lf (V)\n", Vth1 );
    fprintf( fconf, "TRIGGER SOURCE         : %d    [ch1=0,ch2=1,or-trig=2,and-trig=3]\n", 0 );
    fprintf( fconf, "TRIGGER EDGE (R=0,F=1) : %d\n", trig_edge );
    fprintf( fconf, "TEST PULSE FREQUENCY   : %.3lf (Hz)\n", actual_freq );
    fprintf( fconf, "TEST PULSE AMPLITUDE   : %.3lf (V)\n", pulse_amp );
    fprintf( fconf, "TEST PULSE DAC RATE    : %.0lf (Hz)\n", dac_rate );
    fprintf( fconf, "COMMENT                : %s\n", comment );
    fprintf( fconf, "-----------------------------------\n" );

    signal( SIGINT, HandleSigint );
    signal( SIGTERM, HandleSigint );

    aout->push( 0, waveform );

    FILE *ofile                  = NULL;
    long  trigger_num            = 0;
    long  file_opened_at         = -1;  // trigger_num at which the current subrun file was opened
    int   subrun_num             = 0;
    long  trigger_num_lastsubrun = 0;
    long  time_lastsubrun        = 0;

    gettimeofday( &tv, NULL );
    fprintf( fconf, "RUN START : timestamp %ld.%06lu\n", tv.tv_sec, tv.tv_usec );
    fflush( fconf );
    printf( " RUN START : timestamp %ld.%06lu\n", tv.tv_sec, tv.tv_usec );
    time_lastsubrun = tv.tv_sec;

    while ( !stop_requested && trigger_num < n_events ) {
        if ( trigger_num % sub_entries == 0 && trigger_num != file_opened_at ) {
            file_opened_at = trigger_num;
            if ( trigger_num != 0 ) {
                fclose( ofile );
                gettimeofday( &tv, NULL );
                fprintf( fconf, "SUBRUN%d END   : timestamp %ld.%06lu\n", subrun_num, tv.tv_sec, tv.tv_usec );
                fflush( fconf );
                fprintf( fratef, "%d %ld %ld %ld\n", subrun_num, time_lastsubrun, tv.tv_sec, trigger_num - trigger_num_lastsubrun );
                fflush( fratef );
                trigger_num_lastsubrun = trigger_num;
                time_lastsubrun        = tv.tv_sec;
                subrun_num++;
            }
            std::stringstream ss;
            ss << fname << "_" << subrun_num << ".dat";
            ofile = fopen( ss.str( ).c_str( ), "w" );
            if ( ofile == NULL ) {
                printf( "cannot open file %s.\n", ss.str( ).c_str( ) );
                break;
            }
            gettimeofday( &tv, NULL );
            fprintf( fconf, "SUBRUN%d START : timestamp %ld.%06lu\n", subrun_num, tv.tv_sec, tv.tv_usec );
            fflush( fconf );
            printf( "\nSUBRUN%d START : timestamp %ld.%06lu\n", subrun_num, tv.tv_sec, tv.tv_usec );
        }

        ain->startAcquisition( sampling_num );
        std::vector<std::vector<double>> data;
        try {
            data = ain->getSamplesRaw( sampling_num );
        } catch ( const std::exception & ) {
            // No trigger within the timeout: retry (or stop if Ctrl+C was pressed).
            ain->stopAcquisition( );
            continue;
        }
        gettimeofday( &tv, NULL );
        fprintf( ofile, "#Ev. %ld %ld.%06lu\n", trigger_num, tv.tv_sec, tv.tv_usec );
        fprintf( ofile, "#CH1 CH2\n" );
        for ( int samp = 0; samp < sampling_num; samp++ ) {
            fprintf( ofile, "%.0lf %.0lf\n", data[0][samp], data[1][samp] );
        }
        gettimeofday( &tv, NULL );
        fprintf( ofile, "#Write %ld.%06lu\n", tv.tv_sec, tv.tv_usec );
        fflush( ofile );
        ain->stopAcquisition( );
        trigger_num++;
        printf( "\rTRIGGER NUM : %ld / %ld", trigger_num, n_events );
        fflush( stdout );
    }

    // Always switch the test pulse off before leaving.
    aout->stop( 0 );
    aout->enableChannel( 0, false );

    gettimeofday( &tv, NULL );
    if ( ofile ) {
        fclose( ofile );
        fprintf( fconf, "SUBRUN%d END   : timestamp %ld.%06lu\n", subrun_num, tv.tv_sec, tv.tv_usec );
        fprintf( fratef, "%d %ld %ld %ld\n", subrun_num, time_lastsubrun, tv.tv_sec, trigger_num - trigger_num_lastsubrun );
    }
    fprintf( fconf, "RUN END   : timestamp %ld.%06lu\n", tv.tv_sec, tv.tv_usec );
    printf( "\n%s: %ld events\nRUN END   : timestamp %ld.%06lu\n", stop_requested ? "STOPPED" : "DONE", trigger_num, tv.tv_sec, tv.tv_usec );
    fclose( fratef );
    fclose( fconf );

    contextClose( ctx );
    return 0;
}
