#include <algorithm>
#include <fstream>
#include <functional>
#include <iostream>
#include <limits>
#include <string>
#include <utility>
#include <vector>

#include <boost/property_tree/json_parser.hpp>
#include <boost/property_tree/ptree.hpp>

#include "TAxis.h"
#include "TCanvas.h"
#include "TF1.h"
#include "TFile.h"
#include "TGraph.h"
#include "TGraphErrors.h"
#include "TH1D.h"
#include "TLatex.h"
#include "TLegend.h"
#include "TTree.h"

#include "../include/NAPStyle.h"

// Same value as source/CalcRnRate.cc's T_RADON220: Rn-222 mean lifetime = T_half / ln2,
// T_half = 3.8235 d (NNDC). Kept in sync manually since macros here are self-contained.
const double T_RADON220 = 3.824 / log( 2.0 );

using UnixTimeRange = std::pair<ULong64_t, ULong64_t>;

// Same formula as source/CalcRnRate.cc's GetEffectiveExposureDays.
double GetEffectiveExposureDays( double start_days, double end_days, ULong64_t run_start_time, const std::vector<UnixTimeRange> &exclude_ranges )
{
    if ( end_days <= start_days ) {
        return 0.0;
    }

    const double    seconds_per_day = 24.0 * 60.0 * 60.0;
    const ULong64_t start_abs       = static_cast<ULong64_t>( run_start_time + start_days * seconds_per_day );
    const ULong64_t end_abs         = static_cast<ULong64_t>( run_start_time + end_days * seconds_per_day );

    double effective_days = end_days - start_days;
    for ( const auto &range : exclude_ranges ) {
        if ( range.first == 0 && range.second == 0 ) {
            continue;
        }
        if ( range.second < range.first ) {
            continue;
        }

        const ULong64_t overlap_start = std::max( start_abs, range.first );
        const ULong64_t overlap_end   = std::min( end_abs, range.second );
        if ( overlap_end > overlap_start ) {
            effective_days -= static_cast<double>( overlap_end - overlap_start ) / seconds_per_day;
        }
    }

    return std::max( 0.0, effective_days );
}

struct CombinedCounts {
    std::vector<double> bin_edges;    // combined-day coordinates, N+1 entries
    std::vector<double> bin_content;  // N entries (raw counts)
    std::vector<double> bin_exposure; // N entries (effective exposure in days)
};

TF1 *FitCombinedRate( const CombinedCounts &combined, const std::string &name, bool is_rise, double tau_days, double offset_days, double fit_start_days, double fit_end_days )
{
    if ( combined.bin_content.empty( ) ) {
        return nullptr;
    }

    TH1D *hist = new TH1D( ( "h_" + name + "_combined" ).c_str( ), "", static_cast<int>( combined.bin_content.size( ) ), combined.bin_edges.data( ) );
    for ( size_t i = 0; i < combined.bin_content.size( ); ++i ) {
        hist->SetBinContent( static_cast<int>( i ) + 1, combined.bin_content[i] );
    }

    // Data-driven seed/limits: a mostly-zero-count window can otherwise make MIGRAD
    // wander into unphysical negative-rate territory before it finds the (near-zero)
    // minimum. Seeding from the observed count/exposure in the window and clamping
    // the rate to >= 0 keeps the fit both numerically stable and physical.
    double total_count    = 0.0;
    double total_exposure = 0.0;
    for ( size_t i = 0; i < combined.bin_content.size( ); ++i ) {
        if ( combined.bin_edges[i + 1] <= fit_start_days || combined.bin_edges[i] >= fit_end_days )
            continue;
        total_count += combined.bin_content[i];
        total_exposure += combined.bin_exposure[i];
    }
    const double seed_rate  = total_exposure > 0.0 ? std::max( total_count / total_exposure, 0.01 ) : 0.01;
    const double rate_upper = std::max( seed_rate * 50.0, 10.0 );

    const std::vector<double> &bin_edges       = combined.bin_edges;
    const std::vector<double> &bin_exposure    = combined.bin_exposure;
    auto                        exposure_at_time = [bin_edges, bin_exposure]( double t ) {
        auto it  = std::upper_bound( bin_edges.begin( ), bin_edges.end( ), t );
        int  idx = static_cast<int>( std::distance( bin_edges.begin( ), it ) ) - 1;
        idx      = std::max( 0, std::min( static_cast<int>( bin_exposure.size( ) ) - 1, idx ) );
        return bin_exposure[idx];
    };

    TF1 *f_cnt = nullptr;
    if ( is_rise ) {
        std::function<double( const double *, const double * )> expected_count_rise = [exposure_at_time]( const double *x, const double *par ) {
            const double rate = par[0] * ( 1 - exp( -( x[0] + par[2] ) / par[1] ) );
            return rate * exposure_at_time( x[0] );
        };
        f_cnt = new TF1( ( "f_" + name + "_cnt" ).c_str( ), expected_count_rise, fit_start_days, fit_end_days, 3 );
        f_cnt->SetParameter( 0, seed_rate );
        f_cnt->SetParLimits( 0, 0.0, rate_upper );
        f_cnt->FixParameter( 1, tau_days );
        f_cnt->FixParameter( 2, offset_days );
    } else {
        std::function<double( const double *, const double * )> expected_count_flat = [exposure_at_time]( const double *x, const double *par ) { return par[0] * exposure_at_time( x[0] ); };
        f_cnt                                                                       = new TF1( ( "f_" + name + "_cnt" ).c_str( ), expected_count_flat, fit_start_days, fit_end_days, 1 );
        f_cnt->SetParameter( 0, seed_rate );
        f_cnt->SetParLimits( 0, 0.0, rate_upper );
    }

    hist->Fit( f_cnt, "LQ0", "", fit_start_days, fit_end_days );

    // f_cnt (rate * exposure) is only for the fit itself; it dips to ~0 across deadtime/gap
    // bins where exposure is ~0, which would look wrong if drawn directly. For display, build
    // a pure rate-vs-time curve (no exposure weighting) with the same fitted parameters -
    // matching source/CalcRnRate.cc's f_po218/f_po214/f_po212 convention.
    TF1 *f_rate = nullptr;
    if ( is_rise ) {
        f_rate = new TF1( ( "f_" + name ).c_str( ), "[0]*(1-exp(-(x+[2])/[1]))", fit_start_days, fit_end_days );
    } else {
        f_rate = new TF1( ( "f_" + name ).c_str( ), "[0]", fit_start_days, fit_end_days );
    }
    f_rate->SetParameters( f_cnt->GetParameters( ) );
    f_rate->SetParErrors( f_cnt->GetParErrors( ) );

    return f_rate;
}

void CombineRuns( const std::string &run_list_file, const std::string &output_dir )
{
    SetShStyle( );

    std::vector<std::string> root_files;
    std::vector<std::string> config_files;

    std::ifstream infile( run_list_file );
    if ( !infile.is_open( ) ) {
        std::cerr << "Error: Could not open file " << run_list_file << std::endl;
        return;
    }

    std::string line;
    while ( std::getline( infile, line ) ) {
        if ( line.empty( ) || line[0] == '#' )
            continue;
        std::string root_file   = line + "/plots.root";
        std::string config_file = line + "/RD-anaconfig.json";

        root_files.push_back( root_file );
        config_files.push_back( config_file );
    }

    int                         fileIdx          = 0;
    Long64_t                    initial_unixtime = 0;
    std::vector<TGraphErrors *> tg_po214_vec;
    std::vector<TGraphErrors *> tg_po218_vec;
    std::vector<TGraphErrors *> tg_po212_vec;
    std::vector<double>         elapsed_days_vec;

    // Deadtime (excluded) windows carried over from each run's own ana.exclude_unixtime_ranges,
    // converted to elapsed days on the combined timeline (same reference as the data points below).
    std::vector<double> deadtime_x1;
    std::vector<double> deadtime_x2;

    // Per-run raw count histograms and exclude ranges, kept (in their own run-local time
    // coordinates) so the combined-timeline fit below can recompute effective exposure per bin.
    std::vector<TH1D *>                      h_count_po214_vec;
    std::vector<TH1D *>                      h_count_po218_vec;
    std::vector<TH1D *>                      h_count_po212_vec;
    std::vector<Long64_t>                    run_start_unixtime_vec;
    std::vector<std::vector<UnixTimeRange>>  exclude_ranges_vec;

    for ( const auto &file : root_files ) {
        std::cout << "Processing file: " << file << std::endl;
        std::cout << "  Corresponding config file: " << config_files[fileIdx] << std::endl;

        TFile *f = TFile::Open( file.c_str( ) );
        if ( !f || f->IsZombie( ) ) {
            std::cerr << "Error: Could not open ROOT file " << file << std::endl;
            continue;
        }
        boost::property_tree::ptree pt;
        read_json( config_files[fileIdx], pt );
        Long64_t elapsed_time = 0;
        Long64_t unixtime     = static_cast<Long64_t>( pt.get<double>( "DAQ.RUN START" ) );
        if ( initial_unixtime == 0 ) {
            initial_unixtime = unixtime;
        } else {
            elapsed_time = unixtime - initial_unixtime;
        }
        elapsed_days_vec.push_back( elapsed_time / 24.0 / 60.0 / 60.0 );
        run_start_unixtime_vec.push_back( unixtime );

        std::vector<UnixTimeRange> exclude_ranges;
        const auto                 exclude_ranges_node = pt.get_child_optional( "ana.exclude_unixtime_ranges" );
        if ( exclude_ranges_node ) {
            for ( const auto &item : *exclude_ranges_node ) {
                const ULong64_t range_start = static_cast<ULong64_t>( item.second.get<double>( "start", 0.0 ) );
                const ULong64_t range_end   = static_cast<ULong64_t>( item.second.get<double>( "end", 0.0 ) );
                if ( range_start == 0 && range_end == 0 )
                    continue;
                if ( range_end < range_start )
                    continue;
                exclude_ranges.emplace_back( range_start, range_end );
                deadtime_x1.push_back( ( static_cast<double>( range_start ) - static_cast<double>( initial_unixtime ) ) / 86400.0 );
                deadtime_x2.push_back( ( static_cast<double>( range_end ) - static_cast<double>( initial_unixtime ) ) / 86400.0 );
            }
        }
        exclude_ranges_vec.push_back( exclude_ranges );

        TGraphErrors *tg_po214 = dynamic_cast<TGraphErrors *>( f->Get( "tg_po214" ) );
        TGraphErrors *tg_po218 = dynamic_cast<TGraphErrors *>( f->Get( "tg_po218" ) );
        TGraphErrors *tg_po212 = dynamic_cast<TGraphErrors *>( f->Get( "tg_po212" ) );

        tg_po214_vec.push_back( tg_po214 );
        tg_po218_vec.push_back( tg_po218 );
        tg_po212_vec.push_back( tg_po212 );

        h_count_po214_vec.push_back( dynamic_cast<TH1D *>( f->Get( "h_count_po214" ) ) );
        h_count_po218_vec.push_back( dynamic_cast<TH1D *>( f->Get( "h_count_po218" ) ) );
        h_count_po212_vec.push_back( dynamic_cast<TH1D *>( f->Get( "h_count_po212" ) ) );
        fileIdx++;
    }

    TGraphErrors *tg_po214_combined = new TGraphErrors( );
    TGraphErrors *tg_po218_combined = new TGraphErrors( );
    TGraphErrors *tg_po212_combined = new TGraphErrors( );

    for ( size_t i = 0; i < tg_po214_vec.size( ); ++i ) {
        for ( int j = 0; j < tg_po214_vec[i]->GetN( ); ++j ) {
            double x  = tg_po214_vec[i]->GetX( )[j] + elapsed_days_vec[i];
            double y  = tg_po214_vec[i]->GetY( )[j];
            double ex = tg_po214_vec[i]->GetEX( )[j];
            double ey = tg_po214_vec[i]->GetEY( )[j];
            int    n  = tg_po214_combined->GetN( );
            tg_po214_combined->SetPoint( n, x, y );
            tg_po214_combined->SetPointError( n, ex, ey );
        }
        for ( int j = 0; j < tg_po218_vec[i]->GetN( ); ++j ) {
            double x  = tg_po218_vec[i]->GetX( )[j] + elapsed_days_vec[i];
            double y  = tg_po218_vec[i]->GetY( )[j];
            double ex = tg_po218_vec[i]->GetEX( )[j];
            double ey = tg_po218_vec[i]->GetEY( )[j];
            int    n  = tg_po218_combined->GetN( );
            tg_po218_combined->SetPoint( n, x, y );
            tg_po218_combined->SetPointError( n, ex, ey );
        }
        for ( int j = 0; j < tg_po212_vec[i]->GetN( ); ++j ) {
            double x  = tg_po212_vec[i]->GetX( )[j] + elapsed_days_vec[i];
            double y  = tg_po212_vec[i]->GetY( )[j];
            double ex = tg_po212_vec[i]->GetEX( )[j];
            double ey = tg_po212_vec[i]->GetEY( )[j];
            int    n  = tg_po212_combined->GetN( );
            tg_po212_combined->SetPoint( n, x, y );
            tg_po212_combined->SetPointError( n, ex, ey );
        }
    }

    double rate_max = 0.0;
    for ( TGraphErrors *tg : { tg_po214_combined, tg_po218_combined, tg_po212_combined } ) {
        for ( int j = 0; j < tg->GetN( ); ++j ) {
            rate_max = std::max( rate_max, tg->GetY( )[j] + tg->GetEY( )[j] );
        }
    }
    rate_max *= 1.2;  // headroom so top error bars aren't cut off at the frame edge

    // Deadtime mask: same convention as source/CalcRnRate.cc's rnrate.png (kGray,
    // FillStyle 3001 rectangles), now spanning the combined timeline.
    std::vector<double> mask_x;
    std::vector<double> mask_y;
    for ( size_t i = 0; i < deadtime_x1.size( ); ++i ) {
        const double x1 = deadtime_x1[i];
        const double x2 = deadtime_x2[i];
        if ( x2 <= x1 )
            continue;
        mask_x.push_back( x1 );
        mask_y.push_back( 0.0 );
        mask_x.push_back( x2 );
        mask_y.push_back( 0.0 );
        mask_x.push_back( x2 );
        mask_y.push_back( rate_max );
        mask_x.push_back( x1 );
        mask_y.push_back( rate_max );
        mask_x.push_back( x1 );
        mask_y.push_back( 0.0 );
    }
    TGraph *tg_mask = nullptr;
    if ( !mask_x.empty( ) ) {
        tg_mask = new TGraph( static_cast<int>( mask_x.size( ) ), mask_x.data( ), mask_y.data( ) );
        tg_mask->SetFillColor( kGray );
        tg_mask->SetFillStyle( 3001 );
        tg_mask->SetLineColor( kGray );
    }

    // Fit: read the fit window from the combined config that run_combine_runs.py writes
    // to output_dir (union of exclude ranges, fit window extended to cover the full
    // combined range) so the fit follows the same config used to build this plot.
    boost::property_tree::ptree combined_pt;
    double                      fit_win_start_in_days      = 0.0;
    double                      fit_win_end_in_days         = 0.0;
    double                      measurement_offset_in_days = 0.0;
    bool                        have_combined_config        = false;
    try {
        read_json( output_dir + "/RD-anaconfig.json", combined_pt );
        fit_win_start_in_days      = combined_pt.get<double>( "ana.fit_win_start_in_days" );
        fit_win_end_in_days        = combined_pt.get<double>( "ana.fit_win_end_in_days" );
        measurement_offset_in_days = combined_pt.get<double>( "ana.measurement_offset_in_days" );
        have_combined_config        = true;
    } catch ( const std::exception &e ) {
        std::cerr << "Warning: Could not read combined config " << output_dir << "/RD-anaconfig.json (" << e.what( ) << "); skipping fit." << std::endl;
    }

    TF1 *f_po218 = nullptr;
    TF1 *f_po214 = nullptr;
    TF1 *f_po212 = nullptr;
    if ( have_combined_config ) {
        auto build_combined_counts = [&]( const std::vector<TH1D *> &hist_vec ) {
            CombinedCounts combined;
            for ( size_t i = 0; i < hist_vec.size( ); ++i ) {
                TH1D *h = hist_vec[i];
                if ( !h )
                    continue;
                const double offset_days = elapsed_days_vec[i];
                const int    n           = h->GetNbinsX( );
                for ( int b = 1; b <= n; ++b ) {
                    const double local_lo = h->GetXaxis( )->GetBinLowEdge( b );
                    const double local_hi = h->GetXaxis( )->GetBinUpEdge( b );
                    if ( combined.bin_edges.empty( ) ) {
                        combined.bin_edges.push_back( local_lo + offset_days );
                    }
                    combined.bin_edges.push_back( local_hi + offset_days );
                    combined.bin_content.push_back( h->GetBinContent( b ) );
                    combined.bin_exposure.push_back( GetEffectiveExposureDays( local_lo, local_hi, run_start_unixtime_vec[i], exclude_ranges_vec[i] ) );
                }
            }
            return combined;
        };

        CombinedCounts counts_po218 = build_combined_counts( h_count_po218_vec );
        CombinedCounts counts_po214 = build_combined_counts( h_count_po214_vec );
        CombinedCounts counts_po212 = build_combined_counts( h_count_po212_vec );

        f_po218 = FitCombinedRate( counts_po218, "po218", true, T_RADON220, measurement_offset_in_days, fit_win_start_in_days, fit_win_end_in_days );
        f_po214 = FitCombinedRate( counts_po214, "po214", true, T_RADON220, measurement_offset_in_days, fit_win_start_in_days, fit_win_end_in_days );
        f_po212 = FitCombinedRate( counts_po212, "po212", false, 0.0, 0.0, fit_win_start_in_days, fit_win_end_in_days );

        if ( f_po218 )
            std::cout << "Po-218 const: " << f_po218->GetParameter( 0 ) << " +/- " << f_po218->GetParError( 0 ) << std::endl;
        if ( f_po214 )
            std::cout << "Po-214 const: " << f_po214->GetParameter( 0 ) << " +/- " << f_po214->GetParError( 0 ) << std::endl;
        if ( f_po212 )
            std::cout << "Po-212 const: " << f_po212->GetParameter( 0 ) << " +/- " << f_po212->GetParError( 0 ) << std::endl;
    }

    TCanvas *c_rnrate = new TCanvas( "c_rnrate", "Rn rate", 800, 600 );
    tg_po214_combined->SetLineColor( kMagenta + 2 );
    tg_po218_combined->SetLineColor( kCyan + 2 );
    tg_po212_combined->SetLineColor( kGreen + 2 );
    tg_po214_combined->SetMarkerColor( kMagenta + 2 );
    tg_po218_combined->SetMarkerColor( kCyan + 2 );
    tg_po212_combined->SetMarkerColor( kGreen + 2 );
    tg_po214_combined->GetXaxis( )->SetTitle( "Elapsed time (days)" );
    tg_po214_combined->GetYaxis( )->SetTitle( "Rn rate (counts/day)" );
    tg_po214_combined->SetMinimum( 0 );
    tg_po214_combined->SetMaximum( rate_max );
    tg_po214_combined->Draw( "AP" );
    tg_po218_combined->Draw( "P SAME" );
    tg_po212_combined->Draw( "P SAME" );

    if ( tg_mask ) {
        tg_mask->Draw( "F SAME" );
    }

    if ( f_po218 ) {
        f_po218->SetLineColor( kCyan + 2 );
        f_po218->SetLineWidth( 2 );
        f_po218->Draw( "SAME" );
    }
    if ( f_po214 ) {
        f_po214->SetLineColor( kMagenta + 2 );
        f_po214->SetLineWidth( 2 );
        f_po214->Draw( "SAME" );
    }
    if ( f_po212 ) {
        f_po212->SetLineColor( kGreen + 2 );
        f_po212->SetLineWidth( 2 );
        f_po212->Draw( "SAME" );
    }

    if ( f_po218 && f_po214 && f_po212 ) {
        TLatex *latex = new TLatex( );
        latex->SetNDC( );
        latex->SetTextSize( 0.04 );
        latex->SetTextColor( kCyan + 2 );
        latex->DrawLatex( 0.2, 0.8, Form( "Po-218: %.2f #pm %.2f", f_po218->GetParameter( 0 ), f_po218->GetParError( 0 ) ) );
        latex->SetTextColor( kMagenta + 2 );
        latex->DrawLatex( 0.2, 0.75, Form( "Po-214: %.2f #pm %.2f", f_po214->GetParameter( 0 ), f_po214->GetParError( 0 ) ) );
        latex->SetTextColor( kGreen + 2 );
        latex->DrawLatex( 0.2, 0.70, Form( "Po-212: %.2f #pm %.2f", f_po212->GetParameter( 0 ), f_po212->GetParError( 0 ) ) );
    }

    TLegend *leg = new TLegend( 0.7, 0.7, 0.9, 0.9 );
    leg->AddEntry( tg_po218_combined, "Po-218", "p" );
    leg->AddEntry( tg_po214_combined, "Po-214", "p" );
    leg->AddEntry( tg_po212_combined, "Po-212", "p" );
    leg->SetBorderSize( 0 );
    leg->SetFillStyle( 0 );
    leg->Draw( "SAME" );

    c_rnrate->SaveAs( ( output_dir + "/Rn_rate_combined.png" ).c_str( ) );

    return;
}
