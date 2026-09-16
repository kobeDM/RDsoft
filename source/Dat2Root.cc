#include <fstream>
#include <getopt.h>
#include <iostream>
#include <sstream>
#include <string>
#include <tuple>
#include <utility>

#include "TFile.h"
#include "TTree.h"

const int PEDESTAL_SAMPLES = 100;
const int CLOCK_MIN        = 0;
const int CLOCK_MAX        = 1024;

// Fractions of the peak amplitude used to define the rise/fall time
// (10%->90% on the leading edge, 90%->10% on the trailing edge).
const double RISE_FALL_LOW_FRACTION  = 0.1;
const double RISE_FALL_HIGH_FRACTION = 0.9;

// Linear interpolation between two adjacent samples to find the (fractional)
// clock at which the waveform crosses `level`. Returns -1 if `level` lies
// outside [amp[i0], amp[i1]] (should not happen when called from
// GetRiseFallTime, guarded there).
double InterpolateCrossing( int i0, double amp0, int i1, double amp1, double level )
{
    if ( amp1 == amp0 ) {
        return static_cast<double>( i0 );
    }
    const double frac = ( level - amp0 ) / ( amp1 - amp0 );
    return static_cast<double>( i0 ) + frac * static_cast<double>( i1 - i0 );
}

// Compute the rise time (10%->90% of the peak, leading edge) and fall time
// (90%->10% of the peak, trailing edge) of a single-peaked pulse.
// `raw` is the raw ADC waveform, `pedestal` the baseline to subtract,
// `peak_clock` the sample index of the waveform maximum. Each returned value
// is -1 independently if its edge never crosses both thresholds within the
// recorded waveform.
std::pair<double, double> GetRiseFallTime( const short *raw, int clock_max, int peak_clock, double pedestal )
{
    auto amp = [&]( int clock ) { return static_cast<double>( raw[clock] ) - pedestal; };

    const double peak_amp = amp( peak_clock );
    if ( peak_clock <= CLOCK_MIN || peak_clock >= clock_max - 1 || peak_amp <= 0 ) {
        return { -1.0, -1.0 };
    }

    const double low_level  = RISE_FALL_LOW_FRACTION * peak_amp;
    const double high_level = RISE_FALL_HIGH_FRACTION * peak_amp;

    double rise_time = -1.0;
    {
        double t90 = -1.0, t10 = -1.0;
        for ( int clock = peak_clock; clock > CLOCK_MIN; clock-- ) {
            if ( t90 < 0 && amp( clock ) < high_level ) {
                t90 = InterpolateCrossing( clock, amp( clock ), clock + 1, amp( clock + 1 ), high_level );
            }
            if ( t90 >= 0 && amp( clock ) < low_level ) {
                t10 = InterpolateCrossing( clock, amp( clock ), clock + 1, amp( clock + 1 ), low_level );
                break;
            }
        }
        if ( t90 >= 0 && t10 >= 0 ) {
            rise_time = t90 - t10;
        }
    }

    double fall_time = -1.0;
    {
        double t90 = -1.0, t10 = -1.0;
        for ( int clock = peak_clock; clock < clock_max - 1; clock++ ) {
            if ( t90 < 0 && amp( clock ) < high_level ) {
                t90 = InterpolateCrossing( clock - 1, amp( clock - 1 ), clock, amp( clock ), high_level );
            }
            if ( t90 >= 0 && amp( clock ) < low_level ) {
                t10 = InterpolateCrossing( clock - 1, amp( clock - 1 ), clock, amp( clock ), low_level );
                break;
            }
        }
        if ( t90 >= 0 && t10 >= 0 ) {
            fall_time = t10 - t90;
        }
    }

    return { rise_time, fall_time };
}

int main( int argc, char *argv[] )
{
    std::cout << "### Dat2Root ###" << std::endl;
    if ( argc < 2 ) {
        std::cerr << "Usage: " << argv[0] << "[-i <input_file.dat>] [-o <output_file.root>] [-c <config_file>] [-v]" << std::endl;
        return 1;
    }

    int         opt;
    std::string config_file;
    std::string input_file;
    std::string output_file;
    bool        verbose = false;

    while ( ( opt = getopt( argc, argv, "i:o:c:v" ) ) != -1 ) {
        switch ( opt ) {
        case 'i':
            std::cout << "Using input file: " << optarg << std::endl;
            input_file = optarg;
            break;
        case 'o':
            std::cout << "Using output file: " << optarg << std::endl;
            output_file = optarg;
            break;
        case 'c':
            std::cout << "Using config file: " << optarg << std::endl;
            config_file = optarg;
            break;
        case 'v':
            std::cout << "Verbose mode enabled." << std::endl;
            verbose = true;
            break;
        default:
            std::cerr << "Usage: " << argv[0] << "[-i <input_file.dat>] [-o <output_file.root>] [-c <config_file>] [-v]" << std::endl;
            return 1;
        }
    }

    TFile *output = new TFile( output_file.c_str( ), "RECREATE" );
    if ( !output->IsOpen( ) ) {
        std::cerr << "Error: Could not open output file " << output_file << std::endl;
        return 1;
    }
    TTree *tree = new TTree( "tree", "Data from .dat file" );
    if ( !tree ) {
        std::cerr << "Error: Could not create TTree" << std::endl;
        return 1;
    }

    ULong64_t t_event_id      = -1;
    ULong64_t t_timestamp     = 0;
    ULong64_t t_timestamp_end = 0;
    double    t_pedestal_ch1 = 0.0, t_pedestal_ch2 = 0.0;
    int       t_p_max_ch1 = -10000, t_p_max_ch2 = -10000;
    int       t_p_min_ch1 = 10000, t_p_min_ch2 = 10000;
    int       t_p_sum_ch1 = 0, t_p_sum_ch2 = 0;
    int       t_t_max_ch1 = -100, t_t_max_ch2 = -100;
    int       t_t_min_ch1 = -100, t_t_min_ch2 = -100;
    double    t_rise_time_ch1 = -1.0;
    double    t_fall_time_ch1 = -1.0;
    int       t_clock_max = CLOCK_MAX;
    short     t_ch1[CLOCK_MAX];
    short     t_ch2[CLOCK_MAX];
    tree->Branch( "event_id", &t_event_id, "event_id/l" );
    tree->Branch( "timestamp", &t_timestamp, "timestamp/l" );
    tree->Branch( "timestamp_end", &t_timestamp_end, "timestamp_end/l" );
    tree->Branch( "pedestal_ch1", &t_pedestal_ch1, "pedestal_ch1/D" );
    tree->Branch( "pedestal_ch2", &t_pedestal_ch2, "pedestal_ch2/D" );
    tree->Branch( "p_max_ch1", &t_p_max_ch1, "p_max_ch1/I" );
    tree->Branch( "p_max_ch2", &t_p_max_ch2, "p_max_ch2/I" );
    tree->Branch( "p_min_ch1", &t_p_min_ch1, "p_min_ch1/I" );
    tree->Branch( "p_min_ch2", &t_p_min_ch2, "p_min_ch2/I" );
    tree->Branch( "p_sum_ch1", &t_p_sum_ch1, "p_sum_ch1/I" );
    tree->Branch( "p_sum_ch2", &t_p_sum_ch2, "p_sum_ch2/I" );
    tree->Branch( "t_max_ch1", &t_t_max_ch1, "t_max_ch1/I" );
    tree->Branch( "t_max_ch2", &t_t_max_ch2, "t_max_ch2/I" );
    tree->Branch( "t_min_ch1", &t_t_min_ch1, "t_min_ch1/I" );
    tree->Branch( "t_min_ch2", &t_t_min_ch2, "t_min_ch2/I" );
    tree->Branch( "rise_time_ch1", &t_rise_time_ch1, "rise_time_ch1/D" );
    tree->Branch( "fall_time_ch1", &t_fall_time_ch1, "fall_time_ch1/D" );
    tree->Branch( "clock_max", &t_clock_max, "clock_max/I" );
    tree->Branch( "ch1", t_ch1, "ch1[clock_max]/S" );
    tree->Branch( "ch2", t_ch2, "ch2[clock_max]/S" );

    std::ifstream infile( input_file );
    if ( !infile.is_open( ) ) {
        std::cerr << "Error: Could not open input file " << input_file << std::endl;
        return 1;
    }

    std::string line;
    int         info_count = 0;
    int         clock      = 0;
    while ( std::getline( infile, line ) ) {
        std::string tmp;
        int         event_id;
        double      unixtime;
        double      unixtime_end;

        if ( line.empty( ) )
            continue;
        if ( line[0] == '#' )
            info_count++;

        std::istringstream iss( line );
        if ( info_count == 1 ) {  // event_id unixtime
            iss >> tmp >> event_id >> unixtime;
            t_event_id  = event_id;
            t_timestamp = static_cast<ULong64_t>( unixtime );
            continue;
        } else if ( info_count == 2 ) {  // header line
            info_count++;
            continue;
        } else if ( info_count > 3 ) {  // write unixtime
            iss >> tmp >> unixtime_end;
            t_timestamp_end = static_cast<ULong64_t>( unixtime_end );
            t_pedestal_ch1 /= static_cast<double>( PEDESTAL_SAMPLES );
            t_pedestal_ch2 /= static_cast<double>( PEDESTAL_SAMPLES );

            std::tie( t_rise_time_ch1, t_fall_time_ch1 ) = GetRiseFallTime( t_ch1, t_clock_max, t_t_max_ch1, t_pedestal_ch1 );

            tree->Fill( );

            t_pedestal_ch1 = t_pedestal_ch2 = 0.0;
            t_p_max_ch1 = t_p_max_ch2 = -10000;
            t_p_min_ch1 = t_p_min_ch2 = 10000;
            t_p_sum_ch1 = t_p_sum_ch2 = 0;
            t_t_max_ch1 = t_t_max_ch2 = -100;
            t_t_min_ch1 = t_t_min_ch2 = -100;
            t_rise_time_ch1 = t_fall_time_ch1 = -1.0;
            clock                     = 0;
            info_count                = 0;  // reset for next event
            continue;
        }

        int ch1, ch2;
        iss >> ch1 >> ch2;
        if ( clock < PEDESTAL_SAMPLES ) {
            t_pedestal_ch1 += ch1;
            t_pedestal_ch2 += ch2;
        }
        t_ch1[clock] = static_cast<unsigned short>( ch1 );
        t_ch2[clock] = static_cast<unsigned short>( ch2 );
        if ( ch1 > t_p_max_ch1 ) {
            t_p_max_ch1 = ch1;
            t_t_max_ch1 = clock;
        }
        if ( ch2 > t_p_max_ch2 ) {
            t_p_max_ch2 = ch2;
            t_t_max_ch2 = clock;
        }
        if ( ch1 < t_p_min_ch1 ) {
            t_p_min_ch1 = ch1;
            t_t_min_ch1 = clock;
        }
        if ( ch2 < t_p_min_ch2 ) {
            t_p_min_ch2 = ch2;
            t_t_min_ch2 = clock;
        }
        t_p_sum_ch1 += ch1;
        t_p_sum_ch2 += ch2;
        clock++;
    }

    tree->Write( );
    output->Close( );

    std::cout << "Data successfully converted to ROOT format and saved to " << output_file << std::endl;
    std::cout << "### Dat2Root Done ###" << std::endl;

    return 0;
}