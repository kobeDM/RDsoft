#include <algorithm>
#include <cmath>
#include <iostream>
#include <limits>
#include <string>
#include <vector>

#include "TAxis.h"
#include "TCanvas.h"
#include "TFile.h"
#include "TH1D.h"
#include "TLatex.h"
#include "TTree.h"

#include "../include/NAPStyle.h"

void PlotTimestampTrend( const std::string &input_file = "rootfile/RD_chain.root", const std::string &output_dir = ".", double bin_width_sec = 60.0 )
{
    SetNAPStyle( );

    TFile *file = TFile::Open( input_file.c_str( ) );
    if ( !file || file->IsZombie( ) ) {
        std::cerr << "Cannot open file: " << input_file << std::endl;
        return;
    }

    TTree *tree = (TTree *)file->Get( "tree" );
    if ( !tree ) {
        std::cerr << "Cannot find tree in file: " << input_file << std::endl;
        return;
    }

    ULong64_t timestamp;
    tree->SetBranchAddress( "timestamp", &timestamp );

    const Long64_t nentries = tree->GetEntries( );
    if ( nentries == 0 ) {
        std::cerr << "No entries in tree." << std::endl;
        return;
    }

    std::vector<double> timestamps( nentries );
    double              min_ts = std::numeric_limits<double>::max( );
    double              max_ts = std::numeric_limits<double>::lowest( );
    for ( Long64_t i = 0; i < nentries; i++ ) {
        tree->GetEntry( i );
        timestamps[i] = static_cast<double>( timestamp );
        min_ts        = std::min( min_ts, timestamps[i] );
        max_ts        = std::max( max_ts, timestamps[i] );
    }

    const double bin_start = std::floor( min_ts / bin_width_sec ) * bin_width_sec;
    const int    nbins      = std::max( 1, static_cast<int>( std::ceil( ( max_ts - bin_start ) / bin_width_sec ) ) );

    TH1D *h = new TH1D( "h_timestamp_trend", "h_timestamp_trend", nbins, bin_start, bin_start + nbins * bin_width_sec );
    for ( Long64_t i = 0; i < nentries; i++ ) {
        h->Fill( timestamps[i] );
    }

    // timestamp is a Unix epoch time (UTC). SetTimeOffset(0) (no "gmt"
    // option) anchors bin values to the true Unix epoch while rendering
    // labels with the host's local timezone (Asia/Tokyo = JST).
    h->GetXaxis( )->SetTimeDisplay( 1 );
    h->GetXaxis( )->SetTimeOffset( 0 );
    h->GetXaxis( )->SetTimeFormat( "%Y-%m-%d %H:%M:%S" );
    h->GetXaxis( )->SetTitle( "Time (JST)" );
    h->GetXaxis( )->SetLabelSize( 0.03 );
    h->GetYaxis( )->SetTitle( Form( "Events / %.0f s", bin_width_sec ) );
    h->SetLineColor( kBlue + 2 );
    h->SetFillColor( kBlue + 2 );
    h->SetFillStyle( 3001 );

    TCanvas *c = new TCanvas( "c_timestamp_trend", "Timestamp trend", 900, 600 );
    c->SetBottomMargin( 0.18 );
    h->Draw( "HIST" );

    TLatex *title = new TLatex( );
    title->SetNDC( );
    title->SetTextAlign( 22 );
    title->SetTextFont( 42 );
    title->SetTextSize( 0.045 );
    title->DrawLatex( 0.5, 0.965, "Event timestamp histogram" );

    const std::string output_file = output_dir + "/timestamp_trend.png";
    c->SaveAs( output_file.c_str( ) );
    std::cout << "Saved: " << output_file << std::endl;
}
